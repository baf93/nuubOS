//! The Quick Menu without a compositor (minimal stack prototype,
//! NUUBOS_UI_OUTPUT=kms): its surfaces go on a hardware plane above whatever
//! is on the primary one, drawn by the CPU.
//!
//! There is one DRM master per open file, so nuubUI's own open file is used
//! (pidfd_getfd), never a second open. Nothing here asks for page flip events:
//! they belong to the open file and nuubUI reads them.

use crate::{BgraPixel, SurfaceKind, WaylandState};
use drm::buffer::{Buffer, DrmFourcc};
use drm::control::{connector, crtc, dumbbuffer::DumbBuffer, framebuffer, plane, Device as ControlDevice};
use slint::platform::software_renderer::{MinimalSoftwareWindow, RepaintBufferType};
use std::cell::{Cell, RefCell};
use std::os::fd::{AsFd, BorrowedFd, FromRawFd, OwnedFd};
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

struct Card(OwnedFd);
impl AsFd for Card { fn as_fd(&self) -> BorrowedFd<'_> { self.0.as_fd() } }
impl drm::Device for Card {}
impl ControlDevice for Card {}

extern "C" { fn syscall(n: std::ffi::c_long, ...) -> std::ffi::c_long; }
const PIDFD_OPEN: std::ffi::c_long = 434;
const PIDFD_GETFD: std::ffi::c_long = 438;

fn owner_card() -> Result<Card, String> {
    for entry in std::fs::read_dir("/proc").map_err(|e| e.to_string())?.flatten() {
        let Some(pid) = entry.file_name().to_str().and_then(|n| n.parse::<i32>().ok()) else { continue };
        if std::fs::read_to_string(entry.path().join("comm")).map(|c| c.trim() != "nuubui-home").unwrap_or(true) { continue }
        for fd in std::fs::read_dir(entry.path().join("fd")).into_iter().flatten().flatten() {
            if std::fs::read_link(fd.path()).map(|l| !l.to_string_lossy().starts_with("/dev/dri/card")).unwrap_or(true) { continue }
            let Some(n) = fd.file_name().to_str().and_then(|n| n.parse::<i32>().ok()) else { continue };
            unsafe {
                let p = syscall(PIDFD_OPEN, pid, 0);
                if p < 0 { continue }
                let p = OwnedFd::from_raw_fd(p as i32);
                let got = syscall(PIDFD_GETFD, std::os::fd::AsRawFd::as_raw_fd(&p), n, 0);
                if got >= 0 { return Ok(Card(OwnedFd::from_raw_fd(got as i32))) }
            }
        }
    }
    Err("nuubUI has no display open".into())
}

/* The one layer above the game or Home. Everything of ours is composed into it
 * by the CPU: the menu, then the stream overlay, then the notification.
 *
 * DE33 latches only a layer's address at the vblank; its size, place and
 * on/off act at once, in the middle of the picture (a flash). So the layer is
 * always the whole screen, and it goes on and off only while transparent.
 * Going on, it reads the last address until the vblank: the buffers are kept
 * while it is off, and it comes back on the transparent one it went off with. */
pub struct Screen {
    card: Card,
    crtc: crtc::Handle,
    plane: plane::Handle,
    width: u32,
    height: u32,
    layers: RefCell<Vec<Layer>>,
    targets: RefCell<Vec<Target>>,
    next: Cell<usize>,
    on: Cell<bool>,
}

type Rect = (i32, i32, i32, i32);

/* A surface's picture, at its place on the screen. */
struct Layer { id: usize, x: i32, y: i32, width: i32, height: i32, pixels: Vec<BgraPixel>, drawn: bool }

struct Target { dumb: DumbBuffer, fb: framebuffer::Handle, map: *mut u32, stride: usize, stale: Vec<Rect> }

pub struct Overlay { screen: Rc<Screen>, id: usize, size: Option<(u32, u32)> }

impl Screen {
    pub fn open() -> Result<Rc<Self>, String> {
        let card = owner_card()?;
        let err = |e: std::io::Error| e.to_string();
        let res = card.resource_handles().map_err(err)?;
        let (crtc, (w, h)) = res.connectors().iter()
            .filter_map(|c| card.get_connector(*c, false).ok())
            .filter(|c| c.state() == connector::State::Connected)
            .find_map(|c| {
                let crtc = card.get_encoder(c.current_encoder()?).ok()?.crtc()?;
                Some((crtc, card.get_crtc(crtc).ok()?.mode()?.size()))
            })
            .ok_or("no lit display")?;
        /* Without universal planes only overlays are listed; the last one
         * usable here is the topmost. */
        let plane = card.plane_handles().map_err(err)?.into_iter()
            .filter(|p| card.get_plane(*p).map(|i| {
                res.filter_crtcs(i.possible_crtcs()).contains(&crtc) && i.formats().contains(&(DrmFourcc::Argb8888 as u32))
            }).unwrap_or(false))
            .last().ok_or("no overlay plane")?;
        eprintln!("quick-menu: kms: {w}x{h}, plane {plane:?}");
        let screen = Rc::new(Self { card, crtc, plane, width: w as u32, height: h as u32,
            layers: Default::default(), targets: Default::default(), next: Cell::new(1), on: Cell::new(false) });
        /* On at the start, not at the first opening. */
        screen.turn_on().map_err(err)?;
        Ok(screen)
    }

    fn show(&self, n: usize) -> std::io::Result<()> {
        let (w, h) = (self.width, self.height);
        /* Returns once the picture is on screen. */
        self.card.set_plane(self.plane, self.crtc, Some(self.targets.borrow()[n].fb), 0, (0, 0, w, h), (0, 0, w << 16, h << 16))
    }

    /* The layer on, still transparent (new buffers are zeroed). */
    fn turn_on(&self) -> std::io::Result<()> {
        if self.on.get() { return Ok(()); }
        while self.targets.borrow().len() < 2 {
            let mut dumb = self.card.create_dumb_buffer((self.width, self.height), DrmFourcc::Argb8888, 32)?;
            let fb = self.card.add_planar_framebuffer(&Argb(&dumb), drm::control::FbCmd2Flags::empty())?;
            let stride = dumb.pitch() as usize / 4;
            let mut mapping = self.card.map_dumb_buffer(&mut dumb)?;
            let map = mapping.as_mut_ptr() as *mut u32;
            std::mem::forget(mapping);
            self.targets.borrow_mut().push(Target { dumb, fb, map, stride, stale: Vec::new() });
        }
        self.show(1 - self.next.get())?;
        self.on.set(true);
        Ok(())
    }

    /* Only once nothing of ours is visible. */
    fn turn_off(&self) {
        if self.on.replace(false) {
            let _ = self.card.set_plane(self.plane, self.crtc, None, 0, (0, 0, 0, 0), (0, 0, 0, 0));
        }
    }

    /* Composes what changed (and what this buffer missed) and shows it. */
    fn present(&self, dirty: Vec<Rect>) -> std::io::Result<()> {
        self.turn_on()?;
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
        let (x0, y0) = (x.clamp(0, self.width as i32), y.clamp(0, self.height as i32));
        let (x1, y1) = ((x + w).clamp(x0, self.width as i32), (y + h).clamp(y0, self.height as i32));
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

    /* The compositor's policy for the built-in panels (nuubos-wl-output-apply). */
    pub fn scale120(&self) -> u32 {
        if self.width == 720 && (self.height == 720 || self.height == 480) { 135 } else { 120 }
    }
}

impl Overlay {
    pub fn new(screen: &Rc<Screen>, id: usize) -> Self { Self { screen: screen.clone(), id, size: None } }

    pub fn scale120(&self) -> u32 { self.screen.scale120() }

    /* Same places as the layer surfaces (WaylandState::create_overlay).
     * Returns the logical size. */
    pub fn create(&mut self, kind: SurfaceKind) -> (u32, u32) {
        self.destroy();
        let s = self.scale120();
        let logical = |px: u32| px * 120 / s;
        let physical = |l: u32| (l * s + 60) / 120;
        let (sw, sh) = (self.screen.width, self.screen.height);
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
        /* Going on or off acts in the middle of the picture: the part below the
         * beam flashes. Until the kernel does it in the vblank, the layer stays
         * on, transparent. NUUBOS_OVERLAY_OFF=1: off when empty (to compare). */
        if std::env::var_os("NUUBOS_OVERLAY_OFF").is_some() && self.screen.layers.borrow().iter().all(|l| !l.drawn) {
            self.screen.turn_off();
        }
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

impl Drop for Screen {
    fn drop(&mut self) {
        self.turn_off();
        for t in self.targets.borrow_mut().drain(..) {
            unsafe { munmap(t.map as *mut _, t.dumb.pitch() as usize * t.dumb.size().1 as usize); }
            /* nuubUI's open file outlives us: nothing else would free these. */
            let _ = self.card.destroy_framebuffer(t.fb);
            let _ = self.card.destroy_dumb_buffer(t.dumb);
        }
    }
}

impl Drop for Overlay { fn drop(&mut self) { self.destroy(); } }

extern "C" { fn munmap(p: *mut std::ffi::c_void, n: usize) -> i32; }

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
