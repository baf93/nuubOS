//! nuubOS lifecycle splash for Slint: the rasters of splash_core.rs (the
//! port of nuubos-splash-render.h, pixel-identical to the kernel splash and
//! labwc's first frame) as images, plus the track geometry the
//! boot animation draws on (docs/dev/ui.md "Lifecycle
//! splash"). Identical copy in nuubui-home and nuubos-quick-menu (src/src/splash.rs).

pub use crate::splash_core::{load_palette, Palette};
use slint::{Image, Rgba8Pixel, SharedPixelBuffer};

/// Animation timing shared with nuubos-lightingd (its boot shape runs for the
/// same time).
pub const BOOT_FILL_MS: u64 = 700;
pub const BOOT_FADE_MS: u64 = 320;

/// The raster for "boot" | "reboot" | "poweroff" | "full" at physical size.
pub fn image(mode: &str, width: u32, height: u32, palette: &Palette) -> Image {
    let (w, h) = (width.max(1), height.max(1));
    picture(w, h, crate::splash_core::render(w as i32, h as i32, mode, palette))
}

/// Restart and Power Off: the start's picture with `text` in the motto's place
/// and letters. false: no dots for this text, the caption has to be written.
pub fn leaving(text: &str, width: u32, height: u32, palette: &Palette) -> (Image, bool) {
    let (w, h) = (width.max(1), height.max(1));
    let _ = std::fs::write(LEAVING_WORD, crate::splash_core::word_file(text).unwrap_or_default());
    match crate::splash_core::leaving(w as i32, h as i32, text, palette) {
        Some(px) => (picture(w, h, px), true),
        None => (image("reboot", w, h, palette), false),
    }
}

fn picture(w: u32, h: u32, px: Vec<u32>) -> Image {
    let mut buffer = SharedPixelBuffer::<Rgba8Pixel>::new(w, h);
    for (dst, v) in buffer.make_mut_slice().iter_mut().zip(px) {
        *dst = Rgba8Pixel { r: (v >> 16) as u8, g: (v >> 8) as u8, b: v as u8, a: 255 };
    }
    Image::from_rgba8(buffer)
}

/// Track rectangle in physical pixels: (x, y, width, height).
pub fn track(width: u32, height: u32) -> (f32, f32, f32, f32) {
    let g = crate::splash_core::geometry(width.max(1) as i32, height.max(1) as i32);
    (g.track_x8 as f32 / 8.0, g.track_y8 as f32 / 8.0, g.track_w8 as f32 / 8.0, g.track_h8 as f32 / 8.0)
}

/// 0xRRGGBB as a Slint colour.
pub fn color(v: u32) -> slint::Color {
    slint::Color::from_rgb_u8((v >> 16) as u8, (v >> 8) as u8, v as u8)
}

/// One frame of the animation, over the "boot" raster (`top`): `fill` = accent pill on the track between `from` and `to`
/// (fractions of the track width).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Frame {
    pub top_alpha: f32,
    pub fill_from: f32,
    pub fill_to: f32,
    pub fill_alpha: f32,
    pub done: bool,
}

/* M3 emphasized deceleration and a symmetric ease (no trigonometry). */
fn ease_out(t: f32) -> f32 {
    let t = t.clamp(0.0, 1.0);
    1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t)
}

fn ease_in_out(t: f32) -> f32 {
    let t = t.clamp(0.0, 1.0);
    t * t * (3.0 - 2.0 * t)
}

/// The frame of the start's animation at `t` ms: the track fills from its
/// centre, then the splash fades out over nuubUI. Restart and Power Off have
/// none: one still picture that says what is going on (user decision
/// 2026-12-24).
pub fn frame(t: u64) -> Frame {
    let f = |v: u64, d: u64| v as f32 / d as f32;
    let mut out = Frame { top_alpha: 1.0, fill_from: 0.0, fill_to: 0.0, fill_alpha: 0.0, done: false };
    if t < BOOT_FILL_MS {
        let e = ease_out(f(t, BOOT_FILL_MS));
        out.fill_from = 0.5 - 0.5 * e;
        out.fill_to = 0.5 + 0.5 * e;
        out.fill_alpha = 1.0;
        return out;
    }
    let a = 1.0 - ease_in_out(f(t - BOOT_FILL_MS, BOOT_FADE_MS));
    out.done = t >= BOOT_FILL_MS + BOOT_FADE_MS;
    if !out.done {
        out.top_alpha = a;
        out.fill_alpha = a;
    } else {
        out.top_alpha = 0.0;
    }
    out.fill_to = 1.0;
    out
}

/// Restart and Power Off in a text without dots: where it goes, y and height in
/// physical pixels, and its colour (the motto's place and colour at start).
pub fn caption(width: u32, height: u32, palette: &Palette) -> (f32, f32, slint::Color) {
    let g = crate::splash_core::geometry(width.max(1) as i32, height.max(1) as i32);
    (g.motto_y8 as f32 / 8.0, g.cell as f32 * 3.0, color(crate::splash_core::motto_color(palette)))
}

/// The word for nuubos-splash, which draws the very last picture.
pub const LEAVING_WORD: &str = "/run/nuubos/leaving-word";
/// Written once that picture is on the screen: nuubos-lifecycle-finalize goes on.
pub const LEAVING_SHOWN: &str = "/run/nuubos/leaving-shown";
