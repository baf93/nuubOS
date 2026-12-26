#![allow(dead_code)]
// Renders the splash with the Rust port (splash_core.rs) as PPM.
#[path = "../../package/nuubos/nuubui-home/src/src/splash_core.rs"]
mod splash_core;
#[path = "../../package/nuubos/nuubui-home/src/src/splash_words.rs"]
mod splash_words;
use std::io::Write;

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let (path, w, h, mode) = (&a[1], a[2].parse().unwrap(), a[3].parse().unwrap(), &a[4]);
    let p = a.get(5).map(|f| splash_core::parse_palette(&std::fs::read_to_string(f).unwrap())).unwrap_or_default();
    if mode == "words" {
        // Every word: whole on the screen, in the middle, clear of the track.
        let base = splash_core::render(w, h, "reboot", &p);
        let g = splash_core::geometry(w, h);
        for (text, _, _, _) in splash_words::WORDS {
            let px = splash_core::leaving(w, h, text, &p).unwrap();
            let on: Vec<(i32, i32)> = (0..w * h).filter(|&i| px[i as usize] != base[i as usize]).map(|i| (i % w, i / w)).collect();
            let (x0, x1) = (on.iter().map(|d| d.0).min().unwrap(), on.iter().map(|d| d.0).max().unwrap());
            let (y0, y1) = (on.iter().map(|d| d.1).min().unwrap(), on.iter().map(|d| d.1).max().unwrap());
            let track = ((g.track_y8 + g.track_h8) / 8) as i32;
            assert!(x0 > w / 50 && x1 < w - w / 50 && y1 < h - h / 50 && y0 > track, "{text} at {w}x{h}: {x0}-{x1} {y0}-{y1}, track {track}");
            assert!((x0 + x1 - w).abs() <= 2 * g.motto_pitch as i32, "{text}: not in the middle");
        }
        assert!(splash_core::leaving(w, h, "no such word", &p).is_none());
        return;
    }
    if let Some(t) = mode.strip_prefix("file:") {
        std::fs::write(path, splash_core::word_file(t).expect("no dots")).unwrap();
        return;
    }
    let px = match mode.strip_prefix("word:") {
        Some(t) => splash_core::leaving(w, h, t, &p).expect("no dots"),
        None => splash_core::render(w, h, mode, &p),
    };
    let mut out = format!("P6\n{w} {h}\n255\n").into_bytes();
    for v in px {
        out.extend_from_slice(&[(v >> 16) as u8, (v >> 8) as u8, v as u8]);
    }
    std::fs::File::create(path).unwrap().write_all(&out).unwrap();
}
