//! csrc/screen.h: the display's only hand, and csrc/gamewl.c.
extern "C" {
    pub fn screen_open(card: i32, width: *mut i32, height: *mut i32) -> bool;
    pub fn screen_start(fb: u32, width: i32, height: i32) -> bool;
    pub fn screen_mode(width: *mut i32, height: *mut i32, refresh_mhz: *mut i32);
    pub fn screen_event(who: i32) -> i32;
    pub fn screen_owner() -> i32;
    pub fn screen_show(who: i32, fb: u32, width: i32, height: i32) -> bool;
    pub fn screen_busy() -> bool;
    pub fn screen_idle(fb: u32) -> bool;
    pub fn screen_menu(fb: u32, width: i32, height: i32, empty: bool) -> bool;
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
