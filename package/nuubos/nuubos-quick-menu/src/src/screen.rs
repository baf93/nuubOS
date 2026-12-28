//! csrc/screen.h: the display's only hand, and csrc/gamewl.c.
extern "C" {
    pub fn screen_card() -> i32;
    pub fn screen_open(card: i32, width: *mut i32, height: *mut i32) -> bool;
    pub fn screen_start(fb: u32, width: i32, height: i32) -> bool;
    pub fn screen_mode(width: *mut i32, height: *mut i32, refresh_mhz: *mut i32);
    pub fn screen_event(who: i32) -> i32;
    pub fn screen_owner() -> i32;
    pub fn screen_show(who: i32, fb: u32, width: i32, height: i32) -> bool;
    pub fn screen_busy() -> bool;
    pub fn screen_waiting() -> bool;
    pub fn screen_late(afresh: bool) -> i32;
    pub fn screen_idle(fb: u32) -> bool;
    pub fn screen_menu(fb: u32, width: i32, height: i32, empty: bool) -> bool;
    pub fn screen_menu_rest();
    pub fn screen_turn() -> i32;
    pub fn screen_scale120() -> i32;
    pub fn gamewl_start(card: i32) -> i32;
}
pub const HOME: i32 = 0;

/// Upright pictures in buffers that are the panel's way (screen.h).
#[derive(Clone, Copy, PartialEq)]
pub struct Turn { pub turn: i32, pub width: usize, pub height: usize }

impl Turn {
    /// The display in use now: the pictures' upright size and its turn.
    pub fn now() -> Self {
        let (mut w, mut h, mut hz) = (0, 0, 0);
        unsafe { screen_mode(&mut w, &mut h, &mut hz); }
        Self { turn: unsafe { screen_turn() }, width: w as usize, height: h as usize }
    }
    /// The size of its buffers.
    pub fn buffer(&self) -> (usize, usize) {
        if self.turn & 1 == 1 { (self.height, self.width) } else { (self.width, self.height) }
    }
    /// Copies `row` to (x, y) and right of it, all inside the picture.
    ///
    /// # Safety
    /// `map` is a whole buffer() of `stride` pixels a row.
    pub unsafe fn row(&self, row: *const u32, len: usize, x: usize, y: usize, map: *mut u32, stride: usize) {
        if self.turn == 0 {
            std::ptr::copy_nonoverlapping(row, map.add(y * stride + x), len);
            return;
        }
        let (w, h) = (self.width, self.height);
        let (px, py, step) = match self.turn {
            1 => (y, w - 1 - x, -(stride as isize)),
            2 => (w - 1 - x, h - 1 - y, -1),
            _ => (h - 1 - y, x, stride as isize),
        };
        let to = map.add(py * stride + px);
        for i in 0..len { *to.offset(i as isize * step) = *row.add(i); }
    }
}

/// Each pixel of the rectangles (x, y, width, height) once, however they
/// overlap: f(x, y, len) for every run of a row, cut to w x h. The display's
/// memory is slow to write, and what this frame changed is mostly what the
/// last one did.
pub fn runs(rects: &[(i32, i32, i32, i32)], w: usize, h: usize, mut f: impl FnMut(usize, usize, usize)) {
    let mut boxes: Vec<[usize; 4]> = Vec::with_capacity(rects.len());
    for &(x, y, rw, rh) in rects {
        let cut = |v: i32, max: usize| v.max(0).min(max as i32) as usize;
        let b = [cut(x, w), cut(y, h), cut(x + rw, w), cut(y + rh, h)];
        if b[0] < b[2] && b[1] < b[3] { boxes.push(b); }
    }
    boxes.sort_unstable();
    let mut edges: Vec<usize> = boxes.iter().flat_map(|b| [b[1], b[3]]).collect();
    edges.sort_unstable();
    edges.dedup();
    let mut spans: Vec<(usize, usize)> = Vec::new();
    for e in edges.windows(2) {
        spans.clear();
        for b in boxes.iter().filter(|b| b[1] <= e[0] && b[3] >= e[1]) {
            match spans.last_mut() {
                Some(s) if s.1 >= b[0] => s.1 = s.1.max(b[2]),
                _ => spans.push((b[0], b[2])),
            }
        }
        for y in e[0]..e[1] { for s in &spans { f(s.0, y, s.1 - s.0); } }
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn every_pixel_once() {
        let mut seed = 7u32;
        let mut n = |m: u32| { seed = seed.wrapping_mul(1_103_515_245).wrapping_add(12345); ((seed >> 16) % m) as i32 };
        for _ in 0..2000 {
            let rects: Vec<_> = (0..n(7)).map(|_| (n(40) - 8, n(30) - 8, n(30), n(20))).collect();
            let (mut want, mut got) = (vec![0u8; 24 * 16], vec![0u8; 24 * 16]);
            for &(x, y, w, h) in &rects { for j in y..y + h { for i in x..x + w {
                if (0..24).contains(&i) && (0..16).contains(&j) { want[(j * 24 + i) as usize] = 1; }
            } } }
            super::runs(&rects, 24, 16, |x, y, len| for i in x..x + len { got[y * 24 + i] += 1; });
            assert!(want == got, "{rects:?}");
        }
    }
}
