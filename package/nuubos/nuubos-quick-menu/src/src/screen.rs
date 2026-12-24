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
    pub fn screen_menu(fb: u32, width: i32, height: i32) -> bool;
    pub fn screen_scale120() -> i32;
    pub fn gamewl_start(card: i32) -> i32;
}
pub const HOME: i32 = 0;
