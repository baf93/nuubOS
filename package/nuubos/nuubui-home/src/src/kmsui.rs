//! nuubUI straight on the panel (minimal stack prototype, NUUBOS_UI_OUTPUT=kms):
//! a Slint platform with no compositor and no GPU. The CPU draws into normal
//! memory, only what changed is copied into a KMS buffer, a page flip shows
//! it. Input needs nothing here: it comes from inputd over D-Bus.
//!
//! The picture is kept in normal memory because the KMS buffers are uncached
//! for the CPU: blending reads the pixels, and there that is very slow.

use drm::buffer::{Buffer, DrmFourcc};
use drm::control::{dumbbuffer::DumbBuffer, framebuffer, Device as ControlDevice};
use nuubos_quick_menu::screen::{self, Turn};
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
    fn mix(self, o: Self, part: u8) -> Self {
        let m = |shift: u32| (slint::platform::software_renderer::mix_channel((self.0 >> shift) as u8, (o.0 >> shift) as u8, part) as u32) << shift;
        Self(m(16) | m(8) | m(0))
    }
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

type Rect = (i32, i32, i32, i32);

fn rects(r: &PhysicalRegion) -> Vec<Rect> {
    r.iter().map(|(p, s)| (p.x, p.y, s.width as i32, s.height as i32)).collect()
}

struct Target {
    fb: framebuffer::Handle,
    dumb: DumbBuffer,
    map: *mut u32,
    stride: usize,
    /* False until its first picture, which is copied whole; then `stale` is
     * what the frame shown after it changed. */
    used: bool,
    stale: Vec<Rect>,
}

/* Free memory goes back to the system after this many pictures, once nothing
 * has happened for this long. */
const TRIM_FRAMES: u32 = 300;
const QUIET: Duration = Duration::from_secs(3);

/* Drawing and copying, of the 16.7 ms there are. */
const SLOW: Duration = Duration::from_millis(11);

struct Output {
    card: Card,
    targets: Vec<Target>,
    /* Of the size before a TV came or went, until they leave the screen. */
    old: Vec<Target>,
    next: usize,
    lit: bool,
    flipping: bool,
    /* The last picture before a restart is drawn (tell_shown). */
    leaving: bool,
    pixels: Vec<Xrgb>,
    /* Of the pictures, upright, and how their buffers are turned. */
    at: Turn,
}

/* The display's buffers, mapped until give_away(): two, and on a TV a third,
 * where a finished picture waits for its turn. Without it the next one could
 * only be begun once the last was on screen: 25 ms for the picture of a step
 * of a scroll, that takes 25-34 there (Kapow 23 late in 5 s, 2026-12-27). */
fn targets(card: &Card, at: Turn) -> Result<Vec<Target>, String> {
    let (w, h) = at.buffer();
    let err = |what: &str, e: std::io::Error| format!("{what}: {e}");
    let mut targets = Vec::new();
    for _ in 0..if at.width * at.height > PANEL_PIXELS { 3 } else { 2 } {
        let mut dumb: DumbBuffer = card.create_dumb_buffer((w as u32, h as u32), DrmFourcc::Xrgb8888, 32).map_err(|e| err("buffer", e))?;
        let fb = card.add_framebuffer(&dumb, 24, 32).map_err(|e| err("framebuffer", e))?;
        let stride = dumb.pitch() as usize / 4;
        let mut mapping = card.map_dumb_buffer(&mut dumb).map_err(|e| err("map", e))?;
        let map = mapping.as_mut_ptr() as *mut u32;
        std::mem::forget(mapping);
        targets.push(Target { fb, dumb, map, stride, used: false, stale: Vec::new() });
    }
    Ok(targets)
}

/* The largest panel. */
const PANEL_PIXELS: usize = 720 * 720;

fn idle(targets: &[Target]) -> bool { targets.iter().all(|t| unsafe { screen::screen_idle(t.fb.into()) }) }

impl Output {
    fn free(&self, t: Target) {
        let height = t.dumb.size().1 as usize;
        unsafe { munmap(t.map as *mut std::ffi::c_void, t.stride * 4 * height) };
        let _ = self.card.destroy_framebuffer(t.fb);
        let _ = self.card.destroy_dumb_buffer(t.dumb);
    }

    fn sweep(&mut self) {
        if self.old.is_empty() || !idle(&self.old) { return; }
        for t in std::mem::take(&mut self.old) { self.free(t); }
    }

    /* A game has the screen: the picture and the display's buffers go back to
     * the system, once none of them is on screen any more. */
    fn give_away(&mut self) {
        if self.pixels.is_empty() || !idle(&self.targets) { return; }
        for t in std::mem::take(&mut self.targets) { self.free(t); }
        self.pixels = Vec::new();
        unsafe { malloc_trim(0) };
    }

    /* Another display, with pictures of another size? */
    fn resized(&mut self) -> bool {
        let at = Turn::now();
        if at == self.at { return false; }
        self.old.append(&mut self.targets);
        self.pixels = Vec::new();
        self.at = at;
        true
    }

    /* True when the whole picture must be drawn again. */
    fn take_back(&mut self) -> Result<bool, String> {
        if !self.targets.is_empty() {
            for t in &mut self.targets { t.used = false; }
            return Ok(false);
        }
        self.targets = targets(&self.card, self.at)?;
        self.pixels = vec![Xrgb::default(); self.at.width * self.at.height];
        self.next = 0;
        Ok(true)
    }

    fn open() -> Result<Self, String> {
        let err = |what: &str, e: std::io::Error| format!("{what}: {e}");
        let card = Card(std::fs::OpenOptions::new().read(true).write(true).open("/dev/dri/card0").map_err(|e| err("card0", e))?);
        /* The TV if there is one, else the panel. */
        let (mut w, mut h) = (0, 0);
        if !unsafe { screen::screen_open(card.0.as_raw_fd(), &mut w, &mut h) } { return Err("no display".into()); }
        let at = Turn::now();
        let targets = targets(&card, at)?;
        Ok(Self { card, targets, old: Vec::new(), next: 0, lit: false, flipping: false, leaving: false,
            pixels: vec![Xrgb::default(); at.width * at.height], at })
    }

    fn copy(&self, t: &Target, rects: &[Rect]) {
        screen::runs(rects, self.at.width, self.at.height, |x, y, len| {
            let src = &self.pixels[y * self.at.width + x..][..len];
            unsafe { self.at.row(src.as_ptr() as *const u32, len, x, y, t.map, t.stride) }
        });
    }

    /* The frame just drawn, plus what the next buffer missed. */
    fn fill(&mut self, drawn: PhysicalRegion) -> usize {
        let n = self.next;
        let drawn = rects(&drawn);
        let t = &self.targets[n];
        if self.lit && t.used {
            self.copy(t, &[&t.stale[..], &drawn].concat());
        } else {
            self.copy(t, &[(0, 0, self.at.width as i32, self.at.height as i32)]);
        }
        for t in &mut self.targets { t.stale.extend_from_slice(&drawn); }
        self.targets[n].stale.clear();
        self.targets[n].used = true;
        self.next = (n + 1) % self.targets.len();
        n
    }

    fn show(&mut self, n: usize) {
        let (w, h) = self.at.buffer();
        /* False: a game has just taken the screen. */
        self.flipping = unsafe { screen::screen_show(screen::HOME, self.targets[n].fb.into(), w as i32, h as i32) };
    }

    /* While a picture is on its way: the frame just drawn goes to the display's
     * thread, that shows it by itself after that one, also while the next is
     * being drawn here. Given back if there is no free buffer. */
    fn queue(&mut self, drawn: PhysicalRegion) -> Option<PhysicalRegion> {
        if self.targets.len() < 3 || unsafe { screen::screen_waiting() || !screen::screen_idle(self.targets[self.next].fb.into()) } {
            return Some(drawn);
        }
        let n = self.fill(drawn);
        self.show(n);
        None
    }

    /* Copies the frame just drawn and shows it. */
    fn present(&mut self, drawn: PhysicalRegion) -> std::io::Result<()> {
        let n = self.fill(drawn);
        if self.lit {
            self.show(n);
        } else {
            let (w, h) = self.at.buffer();
            if !unsafe { screen::screen_start(self.targets[n].fb.into(), w as i32, h as i32) } { return Err(std::io::Error::other("not lit")); }
            self.lit = true;
            /* On a TV it is not there yet: black was first. */
            self.flipping = unsafe { screen::screen_busy() };
        }
        Ok(())
    }
}

/* A large redraw takes 30-45 ms on one core: Home's on all of them, the
 * menu's over a game on two. NUUBOS_UI_THREADS: to compare. */
fn draw_threads(game: bool) {
    let cores = std::thread::available_parallelism().map_or(1, |n| n.get()).min(4);
    let n = std::env::var("NUUBOS_UI_THREADS").ok().and_then(|v| v.parse().ok()).unwrap_or(if game { cores.min(2) } else { cores });
    slint::platform::software_renderer::set_draw_threads(n);
}

/* Restart, Power Off: Home's next picture is the last one. Once it is on the
 * screen a file says so (nuubos-lifecycle-finalize waits for it). */
static TELL_SHOWN: AtomicBool = AtomicBool::new(false);

pub fn tell_shown() { TELL_SHOWN.store(true, Ordering::SeqCst); }

/* What else to free while a game has the screen (true), or to load again. */
type Lend = Box<dyn Fn(bool)>;
thread_local! { static ON_LEND: RefCell<Option<Lend>> = const { RefCell::new(None) }; }
pub fn on_lend(f: impl Fn(bool) + 'static) { ON_LEND.with(|l| *l.borrow_mut() = Some(Box::new(f))); }
fn lend(game: bool) {
    draw_threads(game);
    ON_LEND.with(|l| if let Some(f) = l.borrow().as_ref() { f(game) });
}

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

fn r_area(o: &Output, pixels: u64) -> u64 { pixels * 100 / (o.at.width * o.at.height) as u64 }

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
        let (w, h) = { let o = self.output.borrow(); (o.at.width as u32, o.at.height as u32) };
        self.window.set_size(PhysicalSize::new(w, h));
        self.window.dispatch_event(WindowEvent::WindowActiveChanged(true));
        self.window.request_redraw();
        let stats = std::env::var_os("NUUBOS_UI_STATS").is_some();
        let (mut frames, mut draw, mut show, mut worst, mut area) = (0u32, Duration::ZERO, Duration::ZERO, Duration::ZERO, 0u64);
        /* Late: pictures more than a refresh after the one before while
         * something moves. Logic: the longest turn before drawing. */
        let (mut late, mut logic) = (0, Duration::ZERO);
        /* What the slowest picture drew. */
        let mut at_worst = String::new();
        /* An animation runs, as of the last try to draw. */
        let mut moving = false;
        let boot_trace = std::env::var_os("NUUBOS_UI_TRACE").is_some();
        let mut since = Instant::now();
        let mut first = true;
        let mut lent = false;
        let mut redraw = false;
        /* While something moves, or after a picture that took most of a
         * refresh, the next one is begun while the last is still on its way,
         * and copied when that is on screen. One ahead, a picture may take
         * almost two refreshes and none is missed: at each step of a scroll
         * two cards are drawn anew (15-25 ms, the others 8), and that lost
         * one picture a step, 50-54 a second (2026-12-25). From rest nothing
         * is on its way: the first press shows as soon as before. */
        let mut slow = false;
        /* Pictures since free memory was last given back. */
        let mut untrimmed = TRIM_FRAMES;
        let mut ahead: Option<PhysicalRegion> = None;
        loop {
            let turn = Instant::now();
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
            logic = logic.max(turn.elapsed());

            let mut out = self.output.borrow_mut();
            /* An animation that changes no pixel now (its slow end): looked at
             * again in a moment, not in a loop. */
            let mut still = false;
            /* Lent: nothing is drawn, the CPU is the game's. */
            if !lent && (!out.flipping || ((slow || moving) && ahead.is_none())) {
                let mut failed = None;
                /* From rest: what came before is no picture to be late after. */
                if stats && !moving && !out.flipping { unsafe { screen::screen_late(true) }; }
                let shown = self.window.draw_if_needed(|r| {
                    let t0 = Instant::now();
                    let width = out.at.width;
                    let before = area;
                    if std::mem::take(&mut redraw) {
                        r.set_repaint_buffer_type(RepaintBufferType::NewBuffer);
                        r.set_repaint_buffer_type(RepaintBufferType::ReusedBuffer);
                    }
                    let region = r.render(&mut out.pixels, width);
                    let t1 = Instant::now();
                    out.leaving |= TELL_SHOWN.swap(false, Ordering::SeqCst);
                    area += region.iter().map(|(_, s)| s.width as u64 * s.height as u64).sum::<u64>();
                    if stats && t1 - t0 > worst { at_worst = format!("{:.0?}", rects(&region)); }
                    /* Held: drawn (that is what asks for the covers), not shown;
                     * the first picture shown is copied whole. */
                    if out.flipping {
                        ahead = out.queue(region);
                    } else if !HOLD.load(Ordering::SeqCst) {
                        if let Err(e) = out.present(region) { failed = Some(e); }
                    }
                    let share = r_area(&out, area - before);
                    if boot_trace && self.start.elapsed() < Duration::from_secs(15) {
                        eprintln!("nuubui-home: kms: frame up {} area {share}% draw {:.1} ms", uptime(), (t1 - t0).as_secs_f32() * 1e3);
                    }
                    frames += 1;
                    untrimmed += 1;
                    draw += t1 - t0; show += t1.elapsed(); worst = worst.max(t0.elapsed());
                    slow = t0.elapsed() > SLOW;
                });
                moving = self.window.has_active_animations();
                still = !shown;
                if let Some(e) = failed { return Err(PlatformError::Other(format!("display: {e}"))); }
                if shown && first && out.lit {
                    first = false;
                    /* Home is there: now the menu and the place for games. */
                    unsafe { screen::gamewl_start(out.card.0.as_raw_fd()) };
                    if let Ok(card) = out.card.0.try_clone() { nuubos_quick_menu::start_inside(card.into()); }
                    eprintln!("nuubui-home: kms: first frame, uptime {}", uptime());
                    /* The start's length, for tests/qa BOOT-7: the first nuubUI of this boot. */
                    if let Ok(mut f) = std::fs::OpenOptions::new().write(true).create_new(true).open("/run/nuubos/home-shown") {
                        let _ = std::io::Write::write_all(&mut f, format!("{}\n", uptime()).as_bytes());
                    }
                }
            }
            if out.leaving && ahead.is_none() {
                out.leaving = false;
                let _ = std::fs::write(crate::splash::LEAVING_SHOWN, "1\n");
            }
            if stats && frames > 0 && since.elapsed() > Duration::from_secs(1) {
                eprintln!("nuubui-home: kms: up {} frames {frames} in {:.2}s draw {:.1} ms copy {:.1} ms worst {:.1} ms area {:.0}% late {late} logic {:.1} ms worst at {at_worst}", uptime(),
                    since.elapsed().as_secs_f32(), draw.as_secs_f32() * 1e3 / frames as f32, show.as_secs_f32() * 1e3 / frames as f32,
                    worst.as_secs_f32() * 1e3, area as f64 * 100.0 / (frames as f64 * (out.at.width * out.at.height) as f64), logic.as_secs_f32() * 1e3);
                late = 0; logic = Duration::ZERO;
                frames = 0; draw = Duration::ZERO; show = Duration::ZERO; worst = Duration::ZERO; area = 0; since = Instant::now();
            } else if frames == 0 { since = Instant::now(); }

            /* While a flip is on its way its event wakes the loop: one frame per refresh. */
            let mut wait = slint::platform::duration_until_next_timer_update();
            if moving && !lent && (!out.flipping || ahead.is_none()) { wait = Some(if still { Duration::from_millis(4) } else { Duration::ZERO }); }
            let trim = untrimmed >= TRIM_FRAMES && out.lit && !lent && wait.is_none_or(|w| w > QUIET);
            if trim { wait = Some(QUIET); }
            let ms = wait.map_or(-1, |d| d.as_micros().div_ceil(1000).min(i32::MAX as u128) as i32);
            let shown = if out.lit { unsafe { screen::screen_event(screen::HOME) } } else { -1 };
            let mut fds = [PollFd { fd: shown, events: 1, revents: 0 }, PollFd { fd: self.woken.as_raw_fd(), events: 1, revents: 0 }];
            if unsafe { poll(fds.as_mut_ptr(), 2, ms) } == 0 && trim {
                untrimmed = 0;
                unsafe { malloc_trim(0) };
            }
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
                if stats {
                    let n = unsafe { screen::screen_late(false) };
                    if moving { late += n; }
                }
                /* Both copy or draw it all again. */
                if lent || resized { ahead = None; }
                if let Some(drawn) = ahead.take() {
                    if out.flipping {
                        ahead = out.queue(drawn);
                    } else {
                        out.present(drawn).map_err(|e| PlatformError::Other(format!("display: {e}")))?;
                    }
                }
                let size = PhysicalSize::new(out.at.width as u32, out.at.height as u32);
                drop(out);
                if resized {
                    /* Home lays itself out again, as on labwc. */
                    self.window.dispatch_event(WindowEvent::ScaleFactorChanged { scale_factor: scale() });
                    self.window.set_size(size);
                }
                if changed { lend(game); }
                if lent {
                    let mut out = self.output.borrow_mut();
                    /* Drawn once more, not shown: what the last picture used
                     * (covers) is let go only by drawing without it. */
                    if changed {
                        let (width, n) = (out.at.width, out.at.width * out.at.height);
                        out.pixels.resize(n, Xrgb::default());
                        self.window.request_redraw();
                        self.window.draw_if_needed(|r| { r.render(&mut out.pixels, width); });
                    }
                    out.give_away();
                }
            }
            if fds[1].revents != 0 { let _ = (&self.woken).read(&mut [0u8; 256]); }
        }
    }
}

fn scale() -> f32 { unsafe { screen::screen_scale120() as f32 / 120.0 } }

/* NUUBOS_UI_TRACE: where the time from exec to the first picture goes. */
pub fn mark(what: &str) {
    if std::env::var_os("NUUBOS_UI_TRACE").is_none() { return; }
    /* This thread so far: at work itself and in the kernel, pages it had to wait for. */
    let stat = std::fs::read_to_string("/proc/thread-self/stat").unwrap_or_default();
    let f: Vec<&str> = stat.rsplit(')').next().unwrap_or("").split(' ').collect();
    let of = |i: usize| f.get(i).copied().unwrap_or("");
    eprintln!("nuubui-home: kms: mark up {} {what} (user {}0 system {}0 ms, pages {}+{})", uptime(), of(12), of(13), of(8), of(10));
}

extern "C" {
    fn prctl(option: i32, a: std::ffi::c_ulong, b: std::ffi::c_ulong, c: std::ffi::c_ulong, d: std::ffi::c_ulong) -> i32;
    fn mallopt(param: i32, value: i32) -> i32;
    fn malloc_trim(pad: usize) -> i32;
    fn munmap(at: *mut std::ffi::c_void, size: usize) -> i32;
}

/* Less memory for the whole process, before its threads start: no 2 MB pages
 * (they stay whole for a few used KB; games keep them) and two heaps instead
 * of one per thread. A picture is a block of its own, the system's again when
 * freed: glibc would move them into the heaps after the first one, and those
 * stayed a third empty. The heaps grow by less than a picture at a time, or
 * one would fit in what they keep ahead. NUUBOS_UI_LEAN=0: without, to compare. */
fn lean() {
    const PR_SET_THP_DISABLE: i32 = 41;
    const M_ARENA_MAX: i32 = -8;
    const M_MMAP_THRESHOLD: i32 = -3;
    const M_TOP_PAD: i32 = -2;
    if std::env::var("NUUBOS_UI_LEAN").as_deref() == Ok("0") { return; }
    unsafe { prctl(PR_SET_THP_DISABLE, 1, 0, 0, 0); mallopt(M_ARENA_MAX, 2); mallopt(M_MMAP_THRESHOLD, 64 << 10); mallopt(M_TOP_PAD, 32 << 10); }
}

/* True when nuubUI now draws straight to the panel. */
pub fn install() -> bool {
    lean();
    draw_threads(false);
    let output = match Output::open() {
        Ok(o) => o,
        Err(e) => { eprintln!("nuubui-home: kms: {e}"); return false; }
    };
    mark("display");
    let Ok((wake, woken)) = UnixStream::pair() else { return false };
    let _ = wake.set_nonblocking(true);
    let _ = woken.set_nonblocking(true);
    let window = MinimalSoftwareWindow::new(RepaintBufferType::ReusedBuffer);
    window.set_size(PhysicalSize::new(output.at.width as u32, output.at.height as u32));
    /* Before the window is built: covers are prepared at the panel's scale. */
    window.dispatch_event(WindowEvent::ScaleFactorChanged { scale_factor: scale() });
    let output = Rc::new(RefCell::new(output));
    PLATFORM.with(|p| *p.borrow_mut() = Some(output.clone()));
    slint::platform::set_platform(Box::new(Kms { window, output, queue: Default::default(),
        wake: Arc::new(wake), woken, start: Instant::now() })).is_ok()
}
