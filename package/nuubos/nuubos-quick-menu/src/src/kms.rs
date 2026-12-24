//! The Quick Menu without a compositor (minimal stack prototype): a thread of
//! nuubUI's process, drawn by the CPU into one layer above Home or the game.
//! csrc/screen.c puts it on screen in the same commit as the picture below.

use crate::{BgraPixel, SurfaceKind, WaylandState};
use drm::buffer::{Buffer, DrmFourcc};
use drm::control::{dumbbuffer::DumbBuffer, framebuffer, Device as ControlDevice};
use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType};
use std::cell::{Cell, RefCell};
use std::os::fd::{AsFd, BorrowedFd, OwnedFd};
use std::rc::Rc;
use wayland_client::{backend::WaylandError, Connection, DispatchError, EventQueue, QueueHandle};

/* The Wayland objects the menu passes around; empty on KMS. */
pub enum Conn { Wayland(Connection), Kms }
pub struct Queue(pub Option<EventQueue<WaylandState>>);
pub struct Qh(pub Option<QueueHandle<WaylandState>>);

impl Conn {
    pub fn flush(&self) -> Result<(), WaylandError> {
        match self { Conn::Wayland(c) => c.flush(), Conn::Kms => Ok(()) }
    }
}
impl Queue {
    pub fn roundtrip(&mut self, state: &mut WaylandState) -> Result<usize, DispatchError> {
        self.0.as_mut().map_or(Ok(0), |q| q.roundtrip(state))
    }
    pub fn blocking_dispatch(&mut self, state: &mut WaylandState) -> Result<usize, DispatchError> {
        self.0.as_mut().map_or(Ok(0), |q| q.blocking_dispatch(state))
    }
}

extern "C" { fn munmap(at: *mut std::ffi::c_void, size: usize) -> i32; }

fn mode() -> (u32, u32) {
    let (mut w, mut h, mut hz) = (0, 0, 0);
    unsafe { crate::screen::screen_mode(&mut w, &mut h, &mut hz) };
    (w as u32, h as u32)
}

struct Card(OwnedFd);
impl AsFd for Card { fn as_fd(&self) -> BorrowedFd<'_> { self.0.as_fd() } }
impl drm::Device for Card {}
impl ControlDevice for Card {}

/* nuubUI's own open display (one DRM master per open file). */
pub static CARD: std::sync::OnceLock<OwnedFd> = std::sync::OnceLock::new();

/* The one layer above the game or Home. Everything of ours is composed into it
 * by the CPU: the menu, then the stream overlay, then the notification.
 *
 * DE33 latches only a layer's address at the vblank; its size, place and
 * on/off act at once, in the middle of the picture (a flash). So the layer is
 * always the whole screen and always on, transparent when empty. */
pub struct Screen {
    card: Card,
    /* Of the pictures; a TV plugged in or out changes it, see fit(). */
    size: Cell<(u32, u32)>,
    layers: RefCell<Vec<Layer>>,
    targets: RefCell<Vec<Target>>,
    next: Cell<usize>,
}

type Rect = (i32, i32, i32, i32);

/* A surface's picture, at its place on the screen. */
struct Layer { id: usize, x: i32, y: i32, width: i32, height: i32, pixels: Vec<BgraPixel>, drawn: bool }

struct Target { fb: framebuffer::Handle, dumb: DumbBuffer, map: *mut u32, stride: usize, stale: Vec<Rect> }

pub struct Overlay { screen: Rc<Screen>, id: usize, size: Option<(u32, u32)> }

impl Screen {
    pub fn open() -> Result<Rc<Self>, String> {
        let err = |e: std::io::Error| e.to_string();
        let card = Card(CARD.get().ok_or("no display")?.try_clone().map_err(err)?);
        let (w, h) = mode();
        let targets = Self::targets(&card, w, h)?;
        let screen = Rc::new(Self { card, size: Cell::new((w, h)), layers: Default::default(), targets: RefCell::new(targets), next: Cell::new(1) });
        screen.show(0)?;
        Ok(screen)
    }

    fn targets(card: &Card, w: u32, h: u32) -> Result<Vec<Target>, String> {
        let err = |e: std::io::Error| e.to_string();
        let mut targets = Vec::new();
        for _ in 0..2 {
            let mut dumb = card.create_dumb_buffer((w, h), DrmFourcc::Argb8888, 32).map_err(err)?;
            let fb = card.add_planar_framebuffer(&Argb(&dumb), drm::control::FbCmd2Flags::empty()).map_err(err)?;
            let stride = dumb.pitch() as usize / 4;
            /* Mapped until fit(); new buffers are zeroed. */
            let mut mapping = card.map_dumb_buffer(&mut dumb).map_err(err)?;
            let map = mapping.as_mut_ptr() as *mut u32;
            std::mem::forget(mapping);
            targets.push(Target { fb, dumb, map, stride, stale: Vec::new() });
        }
        Ok(targets)
    }

    /* The size of the display in use, once nothing of ours is shown: what is
     * open when a TV comes or goes stays as it is, scaled, until it closes. */
    fn fit(&self) {
        let size = mode();
        if size == self.size.get() || !self.layers.borrow().is_empty() { return; }
        let new = match Self::targets(&self.card, size.0, size.1) {
            Ok(t) => t,
            Err(e) => { eprintln!("quick-menu: kms: {e}"); return; }
        };
        let old = self.targets.replace(new);
        self.size.set(size);
        self.next.set(1);
        if let Err(e) = self.show(0) { eprintln!("quick-menu: kms: {e}"); }
        for t in old {
            /* Still there after show()'s second: better leaked than taken
             * off a live screen. */
            if !unsafe { crate::screen::screen_idle(t.fb.into()) } { continue; }
            unsafe { munmap(t.map as *mut std::ffi::c_void, t.stride * 4 * t.dumb.size().1 as usize) };
            let _ = self.card.destroy_framebuffer(t.fb);
            let _ = self.card.destroy_dumb_buffer(t.dumb);
        }
    }

    /* Returns once the picture is on screen. */
    fn show(&self, n: usize) -> Result<(), String> {
        let fb: u32 = self.targets.borrow()[n].fb.into();
        if unsafe { crate::screen::screen_menu(fb, self.size.get().0 as i32, self.size.get().1 as i32) } { Ok(()) } else { Err("the layer was not shown".into()) }
    }

    /* Composes what changed (and what this buffer missed) and shows it. */
    fn present(&self, dirty: Vec<Rect>) -> Result<(), String> {
        let n = self.next.get();
        {
            let mut targets = self.targets.borrow_mut();
            let stale = std::mem::take(&mut targets[n].stale);
            let layers = self.layers.borrow();
            for r in stale.iter().chain(&dirty) { self.compose(&targets[n], &layers, *r); }
            targets[1 - n].stale = dirty;
        }
        self.show(n)?;
        self.next.set(1 - n);
        Ok(())
    }

    fn compose(&self, t: &Target, layers: &[Layer], (x, y, w, h): Rect) {
        let (width, height) = (self.size.get().0 as i32, self.size.get().1 as i32);
        let (x0, y0) = (x.clamp(0, width), y.clamp(0, height));
        let (x1, y1) = ((x + w).clamp(x0, width), (y + h).clamp(y0, height));
        let mut line = vec![BgraPixel::default(); (x1 - x0) as usize];
        for row in y0..y1 {
            line.fill(BgraPixel::default());
            let mut empty = true;
            for l in layers.iter().filter(|l| l.drawn && row >= l.y && row < l.y + l.height) {
                let (a, b) = (x0.max(l.x), x1.min(l.x + l.width));
                if a >= b { continue; }
                let from = ((row - l.y) * l.width + a - l.x) as usize;
                let src = &l.pixels[from..from + (b - a) as usize];
                let dst = &mut line[(a - x0) as usize..(b - x0) as usize];
                if empty { dst.copy_from_slice(src); } else { for (d, s) in dst.iter_mut().zip(src) { d.over(*s); } }
                empty = false;
            }
            unsafe { std::ptr::copy_nonoverlapping(line.as_ptr() as *const u32, t.map.add(row as usize * t.stride + x0 as usize), line.len()) }
        }
    }
}

impl Overlay {
    pub fn new(screen: &Rc<Screen>, id: usize) -> Self { Self { screen: screen.clone(), id, size: None } }

    pub fn scale120(&self) -> u32 {
        self.screen.fit();
        unsafe { crate::screen::screen_scale120() as u32 }
    }

    /* Same places as the layer surfaces (WaylandState::create_overlay).
     * Returns the logical size. */
    pub fn create(&mut self, kind: SurfaceKind) -> (u32, u32) {
        self.destroy();
        let s = self.scale120();
        let logical = |px: u32| px * 120 / s;
        let physical = |l: u32| (l * s + 60) / 120;
        let (sw, sh) = self.screen.size.get();
        let (lw, lh) = match kind {
            SurfaceKind::Volume => (crate::OSD_SURFACE_WIDTH, crate::OSD_SURFACE_HEIGHT),
            SurfaceKind::Toast => (crate::TOAST_SURFACE_WIDTH, crate::TOAST_SURFACE_HEIGHT),
            SurfaceKind::StreamHud => (logical(sw), crate::HUD_SURFACE_HEIGHT),
            SurfaceKind::Keyboard => (logical(sw), crate::KEYBOARD_SURFACE_HEIGHT),
            SurfaceKind::Full | SurfaceKind::Closing => (logical(sw), logical(sh)),
        };
        let (w, h) = (physical(lw).min(sw), physical(lh).min(sh));
        let m = physical(crate::TOAST_SURFACE_MARGIN as u32);
        let (x, y) = match kind {
            SurfaceKind::Volume => ((sw - w) / 2, sh - (h + physical(crate::OSD_SURFACE_MARGIN_BOTTOM as u32)).min(sh)),
            SurfaceKind::Toast => (match crate::TOAST_POSITION.load(std::sync::atomic::Ordering::Relaxed) {
                1 => m.min(sw - w),
                2 => (sw - w) / 2,
                _ => sw - (w + m).min(sw),
            }, m.min(sh - h)),
            SurfaceKind::StreamHud | SurfaceKind::Keyboard => (0, sh - h),
            _ => (0, 0),
        };
        /* Bottom to top: menu 1, stream overlay 3, notification 2. */
        let z = |id: usize| [0, 0, 2, 1][id.min(3)];
        let mut layers = self.screen.layers.borrow_mut();
        layers.push(Layer { id: self.id, x: x as i32, y: y as i32, width: w as i32, height: h as i32,
            pixels: vec![BgraPixel::default(); (w * h) as usize], drawn: false });
        layers.sort_by_key(|l| z(l.id));
        self.size = Some((w, h));
        (lw, lh)
    }

    pub fn exists(&self) -> bool { self.size.is_some() }

    pub fn destroy(&mut self) {
        if self.size.take().is_none() { return; }
        let gone = {
            let mut layers = self.screen.layers.borrow_mut();
            layers.iter().position(|l| l.id == self.id).map(|i| layers.remove(i))
        };
        let Some(l) = gone.filter(|l| l.drawn) else { return };
        let shown = self.screen.present(vec![(l.x, l.y, l.width, l.height)]);
        if let Err(e) = shown { eprintln!("quick-menu: kms: {e}"); }
    }

    pub fn render(&mut self, window: &MinimalSoftwareWindow) -> Result<(), Box<dyn std::error::Error>> {
        let dirty = {
            let mut layers = self.screen.layers.borrow_mut();
            let l = layers.iter_mut().find(|l| l.id == self.id).ok_or("no surface")?;
            let first = !l.drawn;
            let mut region = None;
            window.request_redraw();
            window.draw_if_needed(|r| {
                /* Drawn in cached memory: the KMS buffers are slow to read. */
                r.set_repaint_buffer_type(if first { RepaintBufferType::NewBuffer } else { RepaintBufferType::ReusedBuffer });
                region = Some(r.render(&mut l.pixels, l.width as usize));
            });
            l.drawn = true;
            let region = region.ok_or("nothing drawn")?;
            if first { vec![(l.x, l.y, l.width, l.height)] } else {
                region.iter().map(|(p, s)| (l.x + p.x, l.y + p.y, s.width as i32, s.height as i32)).collect()
            }
        };
        Ok(self.screen.present(dirty)?)
    }
}

impl Drop for Overlay { fn drop(&mut self) { self.destroy(); } }

/* add_framebuffer has no alpha; the planar call takes the format. */
struct Argb<'a>(&'a DumbBuffer);
impl drm::buffer::PlanarBuffer for Argb<'_> {
    fn size(&self) -> (u32, u32) { self.0.size() }
    fn format(&self) -> DrmFourcc { DrmFourcc::Argb8888 }
    fn modifier(&self) -> Option<drm::buffer::DrmModifier> { None }
    fn pitches(&self) -> [u32; 4] { [self.0.pitch(), 0, 0, 0] }
    fn handles(&self) -> [Option<drm::buffer::Handle>; 4] { [Some(self.0.handle()), None, None, None] }
    fn offsets(&self) -> [u32; 4] { [0; 4] }
}
