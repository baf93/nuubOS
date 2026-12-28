/*
 * Beacon, the easter egg of nuubOS 1.1 (user request 2026-12-28; each
 * MAJOR.MINOR gets its codename and its own scene, docs/technical/releasing.md
 * "Codenames"; 1.0 was Atlas, a globe). Confirm five times on the nuubOS row
 * of System Information: a lighthouse on the LED panel of the lifecycle
 * splash (same dot pitch, same palette, so it follows the Mood).
 *
 * A small game: ships come out of the dark towards the rocks. Left and Right
 * turn the light, Up points it ahead; a ship held in it sees the rocks and
 * turns away (a point). One that is not hits them, and a lamp goes out: three
 * and it is over. Ships come faster and closer together. Confirm starts, Back
 * closes. The best score is the user's (/state/users/<id>/beacon), written
 * only when it is beaten. No strings: words and numbers are drawn in dots.
 *
 * Cheap on purpose: every frame is one pixel per dot (about 90x70 pixels),
 * scaled by Slint with image-rendering: pixelated; a mask computed once per
 * window size (the background with transparent rounded dots) turns those
 * pixels into the panel's dots. The timer runs only while the scene shows.
 */

use crate::splash_core::{self, Palette, LOGO, LOGO_ACCENT_COL};
use crate::HomeWindow;
use slint::{ComponentHandle, Image, Rgba8Pixel, SharedPixelBuffer, Timer};
use std::cell::{Cell, RefCell};
use std::time::{Duration, Instant};

const TAPS: u32 = 5;
const TAP_WINDOW: Duration = Duration::from_millis(1500);
const TICK: Duration = Duration::from_millis(33);

/* The light: degrees from straight ahead. */
const REACH: f32 = 80.0;
const STEP: f32 = 13.0;
const TURN: f32 = 240.0;
const HALF_BEAM: f32 = 8.0;
/* How long a ship must be in the light, and how near the rocks are (dots). */
const SEEN: f32 = 0.35;
const ROCKS: f32 = 11.0;
const LAMPS: u32 = 3;

const NAME: &str = "BEACON";
fn glyph(c: char) -> [&'static str; 7] {
    match c {
        'A' => [" ### ", "#   #", "#   #", "#####", "#   #", "#   #", "#   #"],
        'B' => ["#### ", "#   #", "#   #", "#### ", "#   #", "#   #", "#### "],
        'C' => [" ####", "#    ", "#    ", "#    ", "#    ", "#    ", " ####"],
        'E' => ["#####", "#    ", "#    ", "#### ", "#    ", "#    ", "#####"],
        'N' => ["#   #", "##  #", "# # #", "#  ##", "#   #", "#   #", "#   #"],
        'O' => [" ### ", "#   #", "#   #", "#   #", "#   #", "#   #", " ### "],
        '0' => [" ### ", "#   #", "#  ##", "# # #", "##  #", "#   #", " ### "],
        '1' => ["  #  ", " ##  ", "  #  ", "  #  ", "  #  ", "  #  ", " ### "],
        '2' => [" ### ", "#   #", "    #", "   # ", "  #  ", " #   ", "#####"],
        '3' => ["#### ", "    #", "    #", " ### ", "    #", "    #", "#### "],
        '4' => ["   # ", "  ## ", " # # ", "#  # ", "#####", "   # ", "   # "],
        '5' => ["#####", "#    ", "#### ", "    #", "    #", "    #", "#### "],
        '6' => [" ### ", "#    ", "#    ", "#### ", "#   #", "#   #", " ### "],
        '7' => ["#####", "    #", "   # ", "  #  ", "  #  ", "  #  ", "  #  "],
        '8' => [" ### ", "#   #", "#   #", " ### ", "#   #", "#   #", " ### "],
        '9' => [" ### ", "#   #", "#   #", " ####", "    #", "    #", " ### "],
        _ => ["     "; 7],
    }
}

const HOUSE: [&str; 9] = ["  #  ", " # # ", " # # ", " ### ", "  o  ", " ### ", " ooo ", " ### ", "#####"];
/* The lamp is inside its second and third row. */
const LAMP_UP: i32 = 7;
const SHIP: [&str; 4] = ["  #  ", "  ## ", "#####", " ### "];
const STAR: [&str; 5] = ["  #  ", " ### ", "#####", " ### ", " # # "];
const PLAY: [&str; 7] = ["#   ", "##  ", "### ", "####", "### ", "##  ", "#   "];

#[derive(Clone, Copy, PartialEq, Debug)]
enum Phase {
    Intro,
    Play,
    Over,
}

struct Ship {
    angle: f32,
    dist: f32,
    speed: f32,
    seen: f32,
    /* Turned away: seconds since. */
    saved: Option<f32>,
}

struct Game {
    phase: Phase,
    /* Seconds in this phase. */
    t: f32,
    /* How far a ship can be seen coming from: the panel's size. */
    far: f32,
    beam: f32,
    aim: f32,
    ships: Vec<Ship>,
    next: f32,
    score: u32,
    best: u32,
    lamps: u32,
    /* A ship on the rocks: (angle, seconds since). */
    wreck: Option<(f32, f32)>,
    seed: u32,
}

impl Game {
    fn new(far: f32, best: u32, seed: u32) -> Self {
        Game { phase: Phase::Intro, t: 0.0, far, beam: 0.0, aim: 0.0, ships: Vec::new(), next: 0.0,
            score: 0, best, lamps: LAMPS, wreck: None, seed: seed | 1 }
    }

    fn start(&mut self) {
        *self = Game { phase: Phase::Play, next: 0.4, beam: self.beam, ..Game::new(self.far, self.best, self.seed) };
    }

    /* 0..1 */
    fn random(&mut self) -> f32 {
        self.seed ^= self.seed << 13;
        self.seed ^= self.seed >> 17;
        self.seed ^= self.seed << 5;
        (self.seed >> 8) as f32 / (1u32 << 24) as f32
    }

    /* How hard it is: 0 at the start, near 1 after some 40 ships. */
    fn storm(&self) -> f32 {
        1.0 - (-(self.score as f32) / 18.0).exp()
    }

    fn key(&mut self, action: &str) {
        match (self.phase, action) {
            (Phase::Play, "menu_left") => self.aim = (self.aim - STEP).max(-REACH),
            (Phase::Play, "menu_right") => self.aim = (self.aim + STEP).min(REACH),
            (Phase::Play, "menu_up") => self.aim = 0.0,
            (Phase::Intro, "menu_confirm") => self.start(),
            /* Not with the last press of the game. */
            (Phase::Over, "menu_confirm") if self.t > 0.8 => self.start(),
            _ => {}
        }
    }

    fn step(&mut self, dt: f32) {
        self.t += dt;
        if let Some((_, w)) = &mut self.wreck {
            *w += dt;
        }
        self.wreck = self.wreck.filter(|w| w.1 < 0.9);
        match self.phase {
            Phase::Intro => self.aim = 62.0 * (self.t * 0.9).sin(),
            Phase::Over => {}
            Phase::Play => self.sail(dt),
        }
        let left = self.aim - self.beam;
        self.beam += left.clamp(-TURN * dt, TURN * dt);
    }

    fn sail(&mut self, dt: f32) {
        self.next -= dt;
        if self.next <= 0.0 {
            let storm = self.storm();
            /* Not on top of the one before. */
            let mut angle = 0.0;
            for _ in 0..8 {
                angle = (self.random() * 2.0 - 1.0) * (REACH - 6.0);
                if self.ships.last().is_none_or(|s| (s.angle - angle).abs() > 18.0) {
                    break;
                }
            }
            /* The way takes 8 s at the start, 4 s in the end. */
            let speed = (self.far - ROCKS) / (8.0 - 4.0 * storm) * (0.85 + 0.3 * self.random());
            self.ships.push(Ship { angle, dist: self.far, speed, seen: 0.0, saved: None });
            self.next = 2.6 - 1.75 * storm;
        }
        let beam = self.beam;
        let (mut lost, mut score) = (None, 0);
        for s in &mut self.ships {
            if let Some(t) = &mut s.saved {
                *t += dt;
                s.dist += s.speed * 1.6 * dt;
                s.angle += 14.0 * dt * if s.angle < 0.0 { -1.0 } else { 1.0 };
                continue;
            }
            s.dist -= s.speed * dt;
            if (s.angle - beam).abs() <= HALF_BEAM {
                s.seen += dt;
            }
            if s.seen >= SEEN {
                s.saved = Some(0.0);
                score += 1;
            } else if s.dist <= ROCKS {
                lost = Some(s.angle);
            }
        }
        self.score += score;
        self.ships.retain(|s| match s.saved {
            Some(t) => t < 1.6,
            None => s.dist > ROCKS,
        });
        if let Some(a) = lost {
            self.wreck = Some((a, 0.0));
            self.lamps = self.lamps.saturating_sub(1);
            if self.lamps == 0 {
                self.phase = Phase::Over;
                self.t = 0.0;
                self.ships.clear();
            }
        }
    }
}

thread_local! {
    static TIMER: Timer = Timer::default();
    static TAP: Cell<(u32, Option<Instant>)> = const { Cell::new((0, None)) };
    static GAME: RefCell<Option<Game>> = const { RefCell::new(None) };
}

#[derive(Clone, Copy)]
struct Layout {
    cols: u32,
    rows: u32,
    cell: u32,
    ox: u32,
    oy: u32,
}

/* The splash's dot pitch (the logo's cell) over the whole screen. */
fn layout(w: u32, h: u32) -> Layout {
    let cell = splash_core::geometry(w as i32, h as i32).cell.max(3) as u32;
    let (cols, rows) = ((w / cell).max(1), (h / cell).max(1));
    Layout { cols, rows, cell, ox: (w - cols * cell) / 2, oy: (h - rows * cell) / 2 }
}

fn rgb(v: u32) -> [f32; 3] {
    [((v >> 16) & 255) as f32, ((v >> 8) & 255) as f32, (v & 255) as f32]
}

fn mix(a: u32, b: u32, k: f32) -> u32 {
    let (a, b, k) = (rgb(a), rgb(b), k.clamp(0.0, 1.0));
    let c = |i: usize| (a[i] + (b[i] - a[i]) * k).round() as u32;
    (c(0) << 16) | (c(1) << 8) | c(2)
}

/* An unlit dot: the panel of the Discord art, from the Mood's colours. */
fn unlit(p: &Palette) -> u32 {
    mix(p.background, p.surface, 0.4)
}

/* The panel as dots, one colour each. */
struct Dots {
    cols: i32,
    rows: i32,
    px: Vec<u32>,
}

impl Dots {
    fn put(&mut self, x: i32, y: i32, c: u32, k: f32) {
        if x >= 0 && y >= 0 && x < self.cols && y < self.rows && k > 0.0 {
            let at = (y * self.cols + x) as usize;
            self.px[at] = mix(self.px[at], c, k);
        }
    }

    fn art(&mut self, x: i32, y: i32, art: &[&str], c: u32, k: f32) {
        for (row, line) in art.iter().enumerate() {
            for (col, b) in line.bytes().enumerate() {
                match b {
                    b'#' => self.put(x + col as i32, y + row as i32, c, k),
                    b'o' => self.put(x + col as i32, y + row as i32, c, k * 0.45),
                    _ => {}
                }
            }
        }
    }

    fn number(&mut self, x: i32, y: i32, n: u32, c: u32, k: f32) {
        for (i, d) in n.to_string().chars().enumerate() {
            self.art(x + i as i32 * 6, y, &glyph(d), c, k);
        }
    }
}

fn width(n: u32) -> i32 {
    n.to_string().len() as i32 * 6 - 1
}

/* Where the lamp is: the light and the ships' ways start there. */
fn lamp(l: Layout) -> (i32, i32) {
    (l.cols as i32 / 2, l.rows as i32 - 3 - LAMP_UP)
}

/* The farthest corner the light can reach, a little past it. */
fn far(l: Layout) -> f32 {
    let (x, y) = lamp(l);
    ((x * x + y * y) as f32).sqrt().min(1.25 * x.min(y).max(1) as f32) + 4.0
}

fn frame(l: Layout, g: &Game, p: &Palette) -> Vec<u32> {
    let off = unlit(p);
    let mut d = Dots { cols: l.cols as i32, rows: l.rows as i32, px: vec![off; (l.cols * l.rows) as usize] };
    let (lx, ly) = lamp(l);
    let glow = mix(p.accent, p.text, 0.55);
    /* The light: a cone that fades with the distance and at its edges. */
    let on = match g.phase {
        Phase::Intro => (g.t / 0.8).clamp(0.0, 1.0),
        Phase::Play => 1.0,
        Phase::Over => (1.0 - g.t / 0.7).clamp(0.0, 1.0),
    };
    let reach = far(l) * 1.1;
    for y in 0..ly {
        for x in 0..d.cols {
            let (dx, dy) = ((x - lx) as f32, (ly - y) as f32);
            let dist = (dx * dx + dy * dy).sqrt();
            let side = (dx.atan2(dy).to_degrees() - g.beam).abs();
            if side < HALF_BEAM + 1.5 && dist < reach {
                let edge = (1.0 - (side - HALF_BEAM * 0.55).max(0.0) / (HALF_BEAM * 0.45 + 1.5)).clamp(0.0, 1.0);
                d.put(x, y, p.accent, on * edge * (0.62 - 0.44 * dist / reach));
            }
        }
    }
    /* The sea along the bottom, the island, the lighthouse. */
    let bottom = d.rows - 1;
    for x in 0..d.cols {
        let wave = ((x as f32 * 0.55 + g.t * 2.2).sin() * 1.1).round() as i32;
        d.put(x, bottom - 1 + wave.min(1), p.accent, 0.35);
    }
    for (row, half) in [(0, 8), (1, 10), (2, 11)] {
        for x in -half..=half {
            d.put(lx + x, bottom - 2 + row, mix(off, p.text, 0.42), 1.0);
        }
    }
    d.art(lx - 2, bottom - 2 - HOUSE.len() as i32, &HOUSE, p.text, 0.95);
    for y in 0..2 {
        d.put(lx, bottom - 1 - HOUSE.len() as i32 + y, glow, on);
    }
    /* Ships: a shadow in the dark, bright in the light. */
    for s in &g.ships {
        let (sin, cos) = s.angle.to_radians().sin_cos();
        let (x, y) = (lx + (sin * s.dist).round() as i32, ly - (cos * s.dist).round() as i32);
        let (c, k) = match s.saved {
            Some(t) => (glow, (1.0 - t / 1.6).max(0.0)),
            None => (p.text, 0.38 + 0.62 * (s.seen / SEEN).min(1.0)),
        };
        d.art(x - 2, y - 2, &SHIP, c, k);
    }
    if let Some((a, t)) = g.wreck {
        let (sin, cos) = a.to_radians().sin_cos();
        let (x, y, r) = (lx as f32 + sin * ROCKS, ly as f32 - cos * ROCKS, 1.0 + t * 7.0);
        for i in 0..16 {
            let (s, c) = (i as f32 * std::f32::consts::TAU / 16.0).sin_cos();
            d.put((x + s * r).round() as i32, (y - c * r).round() as i32, p.text, 1.0 - t / 0.9);
        }
    }
    let blink = |t: f32| if (t * 1.6).fract() < 0.6 { 1.0 } else { 0.25 };
    match g.phase {
        Phase::Intro => {
            /* nuubOS: a left-to-right sweep from 0.8 s; the name one letter
             * every 0.2 s from 1.8 s; then the triangle: Confirm starts. */
            let logo = LOGO[0].len() as i32;
            let top = ((ly - 32) / 3).max(1);
            let sweep = (g.t - 0.8) / 0.8 * logo as f32;
            for (row, line) in LOGO.iter().enumerate() {
                for (c, ch) in line.bytes().enumerate() {
                    if ch == b'#' {
                        let to = if c as i64 >= LOGO_ACCENT_COL { p.accent } else { p.text };
                        d.put(lx - logo / 2 + c as i32, top + row as i32, to, (sweep - c as f32).clamp(0.0, 1.0));
                    }
                }
            }
            let nx = lx - (NAME.len() as i32 * 6 - 1) / 2;
            for (i, ch) in NAME.chars().enumerate() {
                d.art(nx + i as i32 * 6, top + 10, &glyph(ch), p.text, ((g.t - 1.8) / 0.2 - i as f32).clamp(0.0, 1.0));
            }
            if g.t > 3.4 {
                d.art(lx - 1, top + 21, &PLAY, glow, blink(g.t - 3.4));
            }
        }
        Phase::Play => {
            d.number(2, 2, g.score, p.text, 0.9);
            for i in 0..LAMPS as i32 {
                let k = if (i as u32) < g.lamps { 1.0 } else { 0.15 };
                d.art(d.cols - 4 - i * 4, 2, &["##", "##"], glow, k);
            }
        }
        Phase::Over => {
            let k = ((g.t - 0.5) / 0.5).clamp(0.0, 1.0);
            let top = ((ly - 32) / 3).max(1);
            d.number(lx - width(g.score) / 2, top, g.score, p.text, k);
            /* The star: the best so far. */
            let bx = lx - (width(g.best) + 7) / 2;
            d.art(bx, top + 11, &STAR, p.accent, k);
            d.number(bx + 7, top + 10, g.best, p.accent, k);
            if g.t > 1.2 {
                d.art(lx - 1, top + 21, &PLAY, glow, blink(g.t - 1.2));
            }
        }
    }
    d.px
}

fn picture(l: Layout, px: &[u32]) -> Image {
    let mut buf = SharedPixelBuffer::<Rgba8Pixel>::new(l.cols, l.rows);
    for (dst, v) in buf.make_mut_slice().iter_mut().zip(px) {
        *dst = Rgba8Pixel { r: (v >> 16) as u8, g: (v >> 8) as u8, b: *v as u8, a: 255 };
    }
    Image::from_rgba8(buf)
}

/* The panel's front: the background everywhere except a rounded dot
 * (84 % of the pitch, radius a quarter of it) per cell, as the splash
 * art draws them. */
fn mask(l: Layout, w: u32, h: u32, p: &Palette) -> Image {
    let bg = p.background;
    let mut buf = SharedPixelBuffer::<Rgba8Pixel>::new(w, h);
    let solid = Rgba8Pixel { r: (bg >> 16) as u8, g: (bg >> 8) as u8, b: bg as u8, a: 255 };
    let s = (l.cell as f32 * 0.84).max(2.0);
    let rad = s * 0.25;
    let px = buf.make_mut_slice();
    for (i, dst) in px.iter_mut().enumerate() {
        let (x, y) = ((i as u32 % w) as f32, (i as u32 / w) as f32);
        let (fx, fy) = (x + 0.5 - l.ox as f32, y + 0.5 - l.oy as f32);
        let inside = fx >= 0.0
            && fy >= 0.0
            && fx < (l.cols * l.cell) as f32
            && fy < (l.rows * l.cell) as f32
            && {
                let (u, v) = (fx % l.cell as f32, fy % l.cell as f32);
                let (cx, cy) = (u.clamp(rad, s - rad), v.clamp(rad, s - rad));
                u < s && v < s && (u - cx).powi(2) + (v - cy).powi(2) <= rad * rad
            };
        *dst = if inside { Rgba8Pixel { r: 0, g: 0, b: 0, a: 0 } } else { solid };
    }
    Image::from_rgba8(buf)
}

/// Confirm on the nuubOS row of System Information: the fifth press within
/// 1.5 s of each other opens the scene.
pub fn tap(ui: &HomeWindow) {
    let now = Instant::now();
    let (n, last) = TAP.with(|t| t.get());
    let n = if last.is_some_and(|l| now.duration_since(l) <= TAP_WINDOW) { n + 1 } else { 1 };
    TAP.with(|t| t.set((if n >= TAPS { 0 } else { n }, Some(now))));
    if n >= TAPS {
        open(ui);
    }
}

pub fn is_open(ui: &HomeWindow) -> bool {
    ui.get_egg_open()
}

/// A press while it shows.
pub fn action(ui: &HomeWindow, action: &str) {
    if action == "menu_back" {
        close(ui);
    } else {
        GAME.with(|g| if let Some(g) = g.borrow_mut().as_mut() { g.key(action) });
    }
}

pub fn close(ui: &HomeWindow) {
    TIMER.with(|t| t.stop());
    GAME.with(|g| g.replace(None));
    ui.set_egg_open(false);
    ui.set_egg_frame(Image::default());
    ui.set_egg_mask(Image::default());
}

/* The best score of the active user. */
fn best_file() -> Option<String> {
    let user = std::fs::read_to_string("/run/nuubos/user/active").ok()?;
    let user = user.trim();
    let id = !user.is_empty() && user.bytes().all(|b| b.is_ascii_hexdigit() || b == b'-');
    id.then(|| format!("/state/users/{user}/beacon"))
}

fn read_best(file: &str) -> u32 {
    std::fs::read_to_string(file).ok().and_then(|t| t.trim().parse().ok()).unwrap_or(0)
}

fn write_best(file: &str, best: u32) {
    let new = format!("{file}.new");
    if std::fs::write(&new, format!("{best}\n")).is_ok() {
        let _ = std::fs::rename(&new, file);
    }
}

fn open(ui: &HomeWindow) {
    let size = ui.window().size();
    let scale = ui.window().scale_factor().max(0.1);
    let (w, h) = (size.width.max(1), size.height.max(1));
    let p = splash_core::load_palette();
    let l = layout(w, h);
    let file = best_file();
    let seed = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(1, |d| d.subsec_nanos());
    let game = Game::new(far(l), file.as_deref().map_or(0, read_best), seed);
    ui.set_egg_mask(mask(l, w, h, &p));
    ui.set_egg_frame(picture(l, &frame(l, &game, &p)));
    GAME.with(|g| g.replace(Some(game)));
    ui.set_egg_background(crate::splash::color(p.background));
    ui.set_egg_x(l.ox as f32 / scale);
    ui.set_egg_y(l.oy as f32 / scale);
    ui.set_egg_w((l.cols * l.cell) as f32 / scale);
    ui.set_egg_h((l.rows * l.cell) as f32 / scale);
    ui.set_egg_open(true);
    let mut last = Instant::now();
    let weak = ui.as_weak();
    TIMER.with(|timer| {
        timer.start(slint::TimerMode::Repeated, TICK, move || {
            let Some(ui) = weak.upgrade() else { return };
            /* Settings left by other means (Home, a game): stop drawing. */
            if !ui.get_egg_open() || !ui.get_settings_open() || ui.get_settings_view() != 21 {
                close(&ui);
                return;
            }
            /* A stop of the console (the Quick Menu, a sleep) is not played. */
            let dt = last.elapsed().as_secs_f32().min(0.1);
            last = Instant::now();
            GAME.with(|g| {
                let mut g = g.borrow_mut();
                let Some(g) = g.as_mut() else { return };
                g.step(dt);
                if g.phase == Phase::Over && g.score > g.best {
                    g.best = g.score;
                    if let Some(f) = &file {
                        write_best(f, g.best);
                    }
                }
                ui.set_egg_frame(picture(l, &frame(l, g, &p)));
            });
        });
    });
}

#[cfg(test)]
mod beacon_tests {
    use super::*;
    const SIZES: [(u32, u32); 5] = [(640, 480), (720, 720), (720, 480), (1280, 720), (1920, 1080)];

    /* Plays `seconds`; the keeper turns to the nearest ship when `awake`. */
    fn play(g: &mut Game, seconds: f32, awake: bool) {
        let mut held = 0.0;
        for _ in 0..(seconds * 30.0) as u32 {
            held += 1.0 / 30.0;
            if awake && held > 0.12 {
                held = 0.0;
                let near = g.ships.iter().filter(|s| s.saved.is_none()).min_by(|a, b| a.dist.total_cmp(&b.dist)).map(|s| s.angle);
                match near {
                    Some(a) if a - g.aim > STEP / 2.0 => g.key("menu_right"),
                    Some(a) if g.aim - a > STEP / 2.0 => g.key("menu_left"),
                    _ => {}
                }
            }
            g.step(1.0 / 30.0);
        }
    }

    #[test]
    fn a_keeper_who_sleeps_loses_and_one_who_works_scores() {
        for seed in [1, 77, 123456] {
            let mut g = Game::new(70.0, 0, seed);
            play(&mut g, 3.0, false);
            assert_eq!(g.phase, Phase::Intro);
            g.key("menu_confirm");
            assert_eq!((g.phase, g.lamps, g.score), (Phase::Play, LAMPS, 0));
            g.aim = REACH;
            g.beam = REACH;
            play(&mut g, 40.0, false);
            assert_eq!((g.phase, g.lamps), (Phase::Over, 0));
            g.key("menu_confirm");
            assert_eq!(g.phase, Phase::Play);
            play(&mut g, 30.0, true);
            assert!(g.score >= 8, "seed {seed}: {}", g.score);
        }
    }

    #[test]
    fn it_gets_harder_and_ends() {
        let mut g = Game::new(70.0, 0, 9);
        g.start();
        let easy = g.storm();
        play(&mut g, 600.0, true);
        assert!(g.score > 20 && g.storm() > easy, "{}", g.score);
        g.score = 500;
        assert!(g.storm() <= 1.0);
    }

    #[test]
    fn the_light_stays_within_reach() {
        let mut g = Game::new(70.0, 0, 5);
        g.start();
        for _ in 0..40 {
            g.key("menu_left");
            g.step(0.1);
        }
        assert_eq!(g.beam, -REACH);
        g.key("menu_up");
        assert_eq!(g.aim, 0.0);
    }

    #[test]
    fn the_last_press_of_a_game_does_not_start_the_next() {
        let mut g = Game::new(70.0, 0, 5);
        g.phase = Phase::Over;
        g.key("menu_confirm");
        assert_eq!(g.phase, Phase::Over);
    }

    #[test]
    fn the_best_score_is_kept() {
        let f = std::env::temp_dir().join(format!("beacon-{}", std::process::id()));
        let f = f.to_str().unwrap();
        assert_eq!(read_best(f), 0);
        write_best(f, 42);
        assert_eq!(read_best(f), 42);
        std::fs::write(f, "junk").unwrap();
        assert_eq!(read_best(f), 0);
        std::fs::remove_file(f).unwrap();
    }

    /* Every size draws; BEACON_PICTURES=folder keeps the pictures (PPM). */
    #[test]
    fn every_screen_draws_it() {
        let p = Palette::default();
        for (w, h) in SIZES {
            let l = layout(w, h);
            let mut g = Game::new(far(l), 12, 3);
            play(&mut g, 4.0, false);
            let intro = frame(l, &g, &p);
            g.start();
            play(&mut g, 9.0, true);
            let game = frame(l, &g, &p);
            g.phase = Phase::Over;
            g.t = 2.0;
            let over = frame(l, &g, &p);
            for (name, px) in [("intro", intro), ("game", game), ("over", over)] {
                assert_eq!(px.len(), (l.cols * l.rows) as usize);
                assert!(px.iter().any(|c| *c != unlit(&p)));
                if let Ok(dir) = std::env::var("BEACON_PICTURES") {
                    let mut out = format!("P6 {} {} 255\n", l.cols, l.rows).into_bytes();
                    out.extend(px.iter().flat_map(|c| [(c >> 16) as u8, (c >> 8) as u8, *c as u8]));
                    std::fs::write(format!("{dir}/{name}_{w}x{h}.ppm"), out).unwrap();
                }
            }
        }
    }
}
