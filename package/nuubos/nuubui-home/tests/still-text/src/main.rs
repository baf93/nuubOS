// A text that stands still must still follow its value after the cache of
// laid out texts has been emptied by others (more than 1024 of them).
use slint::platform::software_renderer::{MinimalSoftwareWindow, PremultipliedRgbaColor, RepaintBufferType};
use slint::platform::{Platform, WindowAdapter};
use std::rc::Rc;
slint::slint! {
    export component Ui inherits Window {
        in property <string> clock: "21:43";
        in property <int> round;
        width: 320px; height: 240px; background: black;
        Text { x: 0px; y: 0px; width: 100px; height: 30px; color: white; font-size: 20px; text: root.clock; }
        for i in 60: Text { x: mod(i, 6) * 50px; y: 40px + floor(i / 6) * 18px; width: 50px; height: 18px; color: white; font-size: 11px; text: root.round * 100 + i; }
    }
}
struct P(Rc<MinimalSoftwareWindow>);
impl Platform for P {
    fn create_window_adapter(&self) -> Result<Rc<dyn WindowAdapter>, slint::PlatformError> { Ok(self.0.clone()) }
}
fn main() {
    let win = MinimalSoftwareWindow::new(RepaintBufferType::ReusedBuffer);
    slint::platform::set_platform(Box::new(P(win.clone()))).unwrap();
    let ui = Ui::new().unwrap();
    ui.show().unwrap();
    win.set_size(slint::PhysicalSize::new(320, 240));
    let mut px = vec![PremultipliedRgbaColor::default(); 320 * 240];
    let mut bad = 0;
    win.draw_if_needed(|r| { r.render(&mut px, 320); });
    for round in 1..=60 {
        ui.set_round(round);
        win.draw_if_needed(|r| { r.render(&mut px, 320); });
        if round % 20 != 0 { continue; }
        let top = |p: &[PremultipliedRgbaColor]| p[..320 * 30].iter().map(|c| c.red).collect::<Vec<_>>();
        let before = top(&px);
        ui.set_clock(slint::format!("21:{}", 43 + round / 20));
        win.draw_if_needed(|r| { r.render(&mut px, 320); });
        let ok = top(&px) != before;
        println!("{} the clock after {} texts", if ok { "ok  " } else { "FAIL" }, round * 60);
        bad += !ok as i32;
    }
    std::process::exit((bad > 0) as i32);
}
