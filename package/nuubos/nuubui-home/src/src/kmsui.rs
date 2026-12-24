//! nuubUI straight on the panel (minimal stack prototype, NUUBOS_UI_OUTPUT=kms):
//! a Slint platform with no compositor and no GPU. The CPU draws into normal
//! memory, only what changed is copied into a KMS buffer, a page flip shows
//! it. Input needs nothing here: it comes from inputd over D-Bus.
//!
//! The picture is kept in normal memory because the KMS buffers are uncached
//! for the CPU: blending reads the pixels, and there that is very slow.

use drm::buffer::{Buffer, DrmFourcc};
use drm::control::{dumbbuffer::DumbBuffer, framebuffer, Device as ControlDevice};
use nuubos_quick_menu::screen;
use slint::platform::software_renderer::{MinimalSoftwareWindow, PhysicalRegion, PremultipliedRgbaColor, RepaintBufferType, TargetPixel};
use slint::platform::{EventLoopProxy, Platform, WindowAdapter, WindowEvent};
use slint::{EventLoopError, PhysicalSize, PlatformError};
use std::cell::RefCell;
use std::collections::VecDeque;
use std::io::{Read, Write};
use std::os::fd::{AsFd, AsRawFd, BorrowedFd};
use std::os::unix::net::UnixStream;
use std::rc::Rc;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

struct Card(std::fs::File);
impl AsFd for Card {
    fn as_fd(&self) -> BorrowedFd<'_> { self.0.as_fd() }
}
impl drm::Device for Card {}
impl ControlDevice for Card {}

/* XRGB8888, the panel's own format. */
#[repr(transparent)]
#[derive(Clone, Copy, Default)]
struct Xrgb(u32);

impl TargetPixel for Xrgb {
    #[inline(always)]
    fn blend(&mut self, c: PremultipliedRgbaColor) {
        let a = 255 - c.alpha as u32;
        let part = |v: u32| {
            let x = (v & 0x00ff_00ff) * a + 0x0080_0080;
            ((x + ((x >> 8) & 0x00ff_00ff)) >> 8) & 0x00ff_00ff
        };
        let src = (c.red as u32) << 16 | (c.green as u32) << 8 | c.blue as u32;
        self.0 = (part(self.0) | (part(self.0 >> 8) & 0xff) << 8).wrapping_add(src);
    }
    #[inline(always)]
    fn from_rgb(r: u8, g: u8, b: u8) -> Self {
        Self((r as u32) << 16 | (g as u32) << 8 | b as u32)
    }
}

struct Target {
    fb: framebuffer::Handle,
    dumb: DumbBuffer,
    map: *mut u32,
    stride: usize,
    /* False until its first picture, which is copied whole; then `stale` is
     * what the frame shown after it changed. */
    used: bool,
    stale: Option<PhysicalRegion>,
}

struct Output {
    card: Card,
    targets: Vec<Target>,
    /* Of the size before a TV came or went, until they leave the screen. */
    old: Vec<Target>,
    next: usize,
    lit: bool,
    flipping: bool,
    pixels: Vec<Xrgb>,
    width: usize,
    height: usize,
}

/* Two buffers of the display's, mapped until give_away(). */
fn targets(card: &Card, w: u16, h: u16) -> Result<Vec<Target>, String> {
    let err = |what: &str, e: std::io::Error| format!("{what}: {e}");
    let mut targets = Vec::new();
    for _ in 0..2 {
        let mut dumb: DumbBuffer = card.create_dumb_buffer((w as u32, h as u32), DrmFourcc::Xrgb8888, 32).map_err(|e| err("buffer", e))?;
        let fb = card.add_framebuffer(&dumb, 24, 32).map_err(|e| err("framebuffer", e))?;
        let stride = dumb.pitch() as usize / 4;
        let mut mapping = card.map_dumb_buffer(&mut dumb).map_err(|e| err("map", e))?;
        let map = mapping.as_mut_ptr() as *mut u32;
        std::mem::forget(mapping);
        targets.push(Target { fb, dumb, map, stride, used: false, stale: None });
    }
    Ok(targets)
}

fn idle(targets: &[Target]) -> bool { targets.iter().all(|t| unsafe { screen::screen_idle(t.fb.into()) }) }

fn mode() -> (usize, usize) {
    let (mut w, mut h, mut hz) = (0, 0, 0);
    unsafe { screen::screen_mode(&mut w, &mut h, &mut hz) };
    (w as usize, h as usize)
}

impl Output {
    fn free(&self, t: Target, height: usize) {
        unsafe { munmap(t.map as *mut std::ffi::c_void, t.stride * 4 * height) };
        let _ = self.card.destroy_framebuffer(t.fb);
        let _ = self.card.destroy_dumb_buffer(t.dumb);
    }

    fn sweep(&mut self) {
        if self.old.is_empty() || !idle(&self.old) { return; }
        for t in std::mem::take(&mut self.old) {
            let height = t.dumb.size().1 as usize;
            self.free(t, height);
        }
    }

    /* A game has the screen: the picture and the display's buffers go back to
     * the system, once none of them is on screen any more. */
    fn give_away(&mut self) {
        if self.targets.is_empty() || !idle(&self.targets) { return; }
        for t in std::mem::take(&mut self.targets) { self.free(t, self.height); }
        self.pixels = Vec::new();
        unsafe { malloc_trim(0) };
    }

    /* Another display, with pictures of another size? */
    fn resized(&mut self) -> bool {
        let (w, h) = mode();
        if (w, h) == (self.width, self.height) { return false; }
        self.old.append(&mut self.targets);
        self.pixels = Vec::new();
        self.width = w;
        self.height = h;
        true
    }

    /* True when the whole picture must be drawn again. */
    fn take_back(&mut self) -> Result<bool, String> {
        if !self.targets.is_empty() {
            for t in &mut self.targets { t.used = false; }
            return Ok(false);
        }
        self.targets = targets(&self.card, self.width as u16, self.height as u16)?;
        self.pixels = vec![Xrgb::default(); self.width * self.height];
        self.next = 0;
        Ok(true)
    }

    fn open() -> Result<Self, String> {
        let err = |what: &str, e: std::io::Error| format!("{what}: {e}");
        let card = Card(std::fs::OpenOptions::new().read(true).write(true).open("/dev/dri/card0").map_err(|e| err("card0", e))?);
        /* The TV if there is one, else the panel. */
        let (mut w, mut h) = (0, 0);
        if !unsafe { screen::screen_open(card.0.as_raw_fd(), &mut w, &mut h) } { return Err("no display".into()); }
        let targets = targets(&card, w as u16, h as u16)?;
        let (width, height) = (w as usize, h as usize);
        Ok(Self { card, targets, old: Vec::new(), next: 0, lit: false, flipping: false,
            pixels: vec![Xrgb::default(); width * height], width, height })
    }

    fn copy(&self, t: &Target, region: Option<&PhysicalRegion>) {
        let rows = |x: usize, y: usize, w: usize, h: usize| {
            let (w, h) = (w.min(self.width.saturating_sub(x)), h.min(self.height.saturating_sub(y)));
            for line in y..y + h {
                let src = &self.pixels[line * self.width + x..][..w];
                unsafe { std::ptr::copy_nonoverlapping(src.as_ptr() as *const u32, t.map.add(line * t.stride + x), w) }
            }
        };
        match region {
            None => rows(0, 0, self.width, self.height),
            Some(r) => for (p, s) in r.iter() {
                rows(p.x.max(0) as usize, p.y.max(0) as usize, s.width as usize, s.height as usize);
            },
        }
    }

    /* Copies the frame just drawn (plus what this buffer missed) and shows it. */
    fn present(&mut self, drawn: PhysicalRegion) -> std::io::Result<()> {
        let n = self.next;
        if self.lit {
            let t = &self.targets[n];
            if t.used {
                self.copy(t, t.stale.as_ref());
                self.copy(t, Some(&drawn));
            } else {
                self.copy(t, None);
            }
            /* False: a game has just taken the screen. */
            self.flipping = unsafe { screen::screen_show(screen::HOME, t.fb.into(), self.width as i32, self.height as i32) };
        } else {
            self.copy(&self.targets[n], None);
            let fb = self.targets[n].fb.into();
            if !unsafe { screen::screen_start(fb, self.width as i32, self.height as i32) } { return Err(std::io::Error::other("not lit")); }
            self.lit = true;
            /* On a TV it is not there yet: black was first. */
            self.flipping = unsafe { screen::screen_busy() };
        }
        self.targets[n].used = true;
        self.next = 1 - n;
        self.targets[1 - n].stale = Some(drawn);
        Ok(())
    }
}

/* What else to free while a game has the screen (true), or to load again. */
type Lend = Box<dyn Fn(bool)>;
thread_local! { static ON_LEND: RefCell<Option<Lend>> = const { RefCell::new(None) }; }
pub fn on_lend(f: impl Fn(bool) + 'static) { ON_LEND.with(|l| *l.borrow_mut() = Some(Box::new(f))); }
fn lend(game: bool) { ON_LEND.with(|l| if let Some(f) = l.borrow().as_ref() { f(game) }); }

/* No frame on screen until Home is complete (warm start): the still splash is there. */
static HOLD: AtomicBool = AtomicBool::new(false);

pub fn hold(on: bool) { HOLD.store(on, Ordering::SeqCst); }

thread_local! { static PLATFORM: RefCell<Option<Rc<RefCell<Output>>>> = const { RefCell::new(None) }; }

type Job = Box<dyn FnOnce() + Send>;

#[derive(Default)]
struct Queue { jobs: VecDeque<Job>, quit: bool }

struct Proxy { queue: Arc<Mutex<Queue>>, wake: Arc<UnixStream> }

impl EventLoopProxy for Proxy {
    fn quit_event_loop(&self) -> Result<(), EventLoopError> {
        self.queue.lock().unwrap().quit = true;
        let _ = (&*self.wake).write(&[1]);
        Ok(())
    }
    fn invoke_from_event_loop(&self, job: Job) -> Result<(), EventLoopError> {
        self.queue.lock().unwrap().jobs.push_back(job);
        /* A full socket already wakes the loop. */
        let _ = (&*self.wake).write(&[1]);
        Ok(())
    }
}

struct Kms {
    window: Rc<MinimalSoftwareWindow>,
    output: Rc<RefCell<Output>>,
    queue: Arc<Mutex<Queue>>,
    wake: Arc<UnixStream>,
    woken: UnixStream,
    start: Instant,
}

#[repr(C)]
struct PollFd { fd: i32, events: i16, revents: i16 }
extern "C" {
    fn poll(fds: *mut PollFd, n: std::ffi::c_ulong, timeout: i32) -> i32;
    fn read(fd: i32, to: *mut u8, n: usize) -> isize;
}

fn r_area(o: &Output, pixels: u64) -> u64 { pixels * 100 / (o.width * o.height) as u64 }

fn uptime() -> String {
    std::fs::read_to_string("/proc/uptime").unwrap_or_default().split(' ').next().unwrap_or("").to_string()
}

impl Platform for Kms {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, PlatformError> { Ok(self.window.clone()) }
    fn duration_since_start(&self) -> Duration { self.start.elapsed() }
    fn new_event_loop_proxy(&self) -> Option<Box<dyn EventLoopProxy>> {
        Some(Box::new(Proxy { queue: self.queue.clone(), wake: self.wake.clone() }))
    }

    fn run_event_loop(&self) -> Result<(), PlatformError> {
        let (w, h) = { let o = self.output.borrow(); (o.width as u32, o.height as u32) };
        self.window.set_size(PhysicalSize::new(w, h));
        self.window.dispatch_event(WindowEvent::WindowActiveChanged(true));
        self.window.request_redraw();
        let stats = std::env::var_os("NUUBOS_UI_STATS").is_some();
        let (mut frames, mut draw, mut show, mut worst, mut area) = (0u32, Duration::ZERO, Duration::ZERO, Duration::ZERO, 0u64);
        let boot_trace = std::env::var_os("NUUBOS_UI_TRACE").is_some();
        let mut since = Instant::now();
        let mut first = true;
        let mut lent = false;
        let mut redraw = false;
        loop {
            loop {
                let job = {
                    let mut q = self.queue.lock().unwrap();
                    if q.quit { q.quit = false; return Ok(()); }
                    q.jobs.pop_front()
                };
                let Some(job) = job else { break };
                job();
            }
            slint::platform::update_timers_and_animations();

            let mut out = self.output.borrow_mut();
            /* Lent: nothing is drawn, the CPU is the game's. */
            if !out.flipping && !lent {
                let mut failed = None;
                let shown = self.window.draw_if_needed(|r| {
                    let t0 = Instant::now();
                    let width = out.width;
                    let before = area;
                    if std::mem::take(&mut redraw) {
                        r.set_repaint_buffer_type(RepaintBufferType::NewBuffer);
                        r.set_repaint_buffer_type(RepaintBufferType::ReusedBuffer);
                    }
                    let region = r.render(&mut out.pixels, width);
                    let t1 = Instant::now();
                    area += region.iter().map(|(_, s)| s.width as u64 * s.height as u64).sum::<u64>();
                    /* Held: drawn (that is what asks for the covers), not shown;
                     * the first picture shown is copied whole. */
                    if !HOLD.load(Ordering::SeqCst) {
                        if let Err(e) = out.present(region) { failed = Some(e); }
                    }
                    let share = r_area(&out, area - before);
                    if boot_trace && self.start.elapsed() < Duration::from_secs(15) {
                        eprintln!("nuubui-home: kms: frame up {} area {share}% draw {:.1} ms", uptime(), (t1 - t0).as_secs_f32() * 1e3);
                    }
                    frames += 1;
                    draw += t1 - t0; show += t1.elapsed(); worst = worst.max(t0.elapsed());
                });
                if let Some(e) = failed { return Err(PlatformError::Other(format!("display: {e}"))); }
                if shown && first && out.lit {
                    first = false;
                    /* Home is there: now the menu and the place for games. */
                    unsafe { screen::gamewl_start(out.card.0.as_raw_fd()) };
                    if let Ok(card) = out.card.0.try_clone() { nuubos_quick_menu::start_inside(card.into()); }
                    eprintln!("nuubui-home: kms: first frame, uptime {}", uptime());
                }
            }
            if stats && frames > 0 && since.elapsed() > Duration::from_secs(1) {
                eprintln!("nuubui-home: kms: up {} frames {frames} in {:.2}s draw {:.1} ms copy {:.1} ms worst {:.1} ms area {:.0}%", uptime(),
                    since.elapsed().as_secs_f32(), draw.as_secs_f32() * 1e3 / frames as f32, show.as_secs_f32() * 1e3 / frames as f32,
                    worst.as_secs_f32() * 1e3, area as f64 * 100.0 / (frames as f64 * (out.width * out.height) as f64));
                frames = 0; draw = Duration::ZERO; show = Duration::ZERO; worst = Duration::ZERO; area = 0; since = Instant::now();
            } else if frames == 0 { since = Instant::now(); }

            /* While a flip is on its way its event wakes the loop: one frame per refresh. */
            let mut wait = slint::platform::duration_until_next_timer_update();
            if self.window.has_active_animations() && !out.flipping && !lent { wait = Some(Duration::ZERO); }
            let ms = wait.map_or(-1, |d| d.as_micros().div_ceil(1000).min(i32::MAX as u128) as i32);
            let shown = if out.lit { unsafe { screen::screen_event(screen::HOME) } } else { -1 };
            let mut fds = [PollFd { fd: shown, events: 1, revents: 0 }, PollFd { fd: self.woken.as_raw_fd(), events: 1, revents: 0 }];
            unsafe { poll(fds.as_mut_ptr(), 2, ms) };
            if fds[0].revents != 0 {
                let mut n = [0u8; 8];
                unsafe { read(shown, n.as_mut_ptr(), 8) };
                let game = unsafe { screen::screen_owner() } != screen::HOME;
                out.sweep();
                let resized = out.resized();
                if (lent || resized) && !game {
                    /* Ours again: copied whole, and drawn whole if the
                     * picture was given away (the switch forgets what the
                     * renderer has drawn). */
                    if out.take_back().map_err(PlatformError::Other)? {
                        redraw = true;
                    }
                    self.window.request_redraw();
                }
                let changed = lent != game;
                lent = game;
                out.flipping = !game && unsafe { screen::screen_busy() };
                if lent { out.give_away(); }
                let size = PhysicalSize::new(out.width as u32, out.height as u32);
                drop(out);
                if resized {
                    /* Home lays itself out again, as on labwc. */
                    self.window.dispatch_event(WindowEvent::ScaleFactorChanged { scale_factor: scale() });
                    self.window.set_size(size);
                }
                if changed { lend(game); }
            }
            if fds[1].revents != 0 { let _ = (&self.woken).read(&mut [0u8; 256]); }
        }
    }
}

fn scale() -> f32 { unsafe { screen::screen_scale120() as f32 / 120.0 } }

/* NUUBOS_UI_TRACE: where the time from exec to the first picture goes. */
pub fn mark(what: &str) {
    if std::env::var_os("NUUBOS_UI_TRACE").is_some() { eprintln!("nuubui-home: kms: mark up {} {what}", uptime()); }
}

extern "C" {
    fn prctl(option: i32, a: std::ffi::c_ulong, b: std::ffi::c_ulong, c: std::ffi::c_ulong, d: std::ffi::c_ulong) -> i32;
    fn mallopt(param: i32, value: i32) -> i32;
    fn malloc_trim(pad: usize) -> i32;
    fn munmap(at: *mut std::ffi::c_void, size: usize) -> i32;
}

/* Less memory for the whole process, before its threads start: no 2 MB pages
 * (they stay whole for a few used KB; games keep them) and two heaps instead
 * of one per thread. NUUBOS_UI_LEAN=0: without, to compare. */
fn lean() {
    const PR_SET_THP_DISABLE: i32 = 41;
    const M_ARENA_MAX: i32 = -8;
    if std::env::var("NUUBOS_UI_LEAN").as_deref() == Ok("0") { return; }
    unsafe { prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0); mallopt(M_ARENA_MAX, 2); }
}

/* True when nuubUI now draws straight to the panel. */
pub fn install() -> bool {
    lean();
    let output = match Output::open() {
        Ok(o) => o,
        Err(e) => { eprintln!("nuubui-home: kms: {e}"); return false; }
    };
    let Ok((wake, woken)) = UnixStream::pair() else { return false };
    let _ = wake.set_nonblocking(true);
    let _ = woken.set_nonblocking(true);
    let window = MinimalSoftwareWindow::new(RepaintBufferType::ReusedBuffer);
    window.set_size(PhysicalSize::new(output.width as u32, output.height as u32));
    /* Before the window is built: covers are prepared at the panel's scale. */
    window.dispatch_event(WindowEvent::ScaleFactorChanged { scale_factor: scale() });
    let output = Rc::new(RefCell::new(output));
    PLATFORM.with(|p| *p.borrow_mut() = Some(output.clone()));
    slint::platform::set_platform(Box::new(Kms { window, output, queue: Default::default(),
        wake: Arc::new(wake), woken, start: Instant::now() })).is_ok()
}
