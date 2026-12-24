/* Theme Studio's live view (docs/dev/theming.md "Theme Studio, live"):
 * on "studio-map" in the control FIFO, the themeable parts on the screen
 * as shown go to /run/nuubos/studio/map.json for the web page, which
 * draws them over its screenshot of the console (nuubos-admind
 * studio.view). A part is an element of home.slint tagged
 * `accessible-id: "t:<part>"` (a component of theme.json, or "el:<id>" for
 * a free-layout element); the walk reads the live item tree of the window
 * (i-slint-core, no debug info needed) and skips what is clipped away or
 * faded out. Logical coordinates; the page scales them by `scale` to the
 * screenshot's pixels. */

use crate::HomeWindow;
use i_slint_core::accessibility::AccessibleStringProperty;
use i_slint_core::item_tree::{ItemRc, ParentItemTraversalMode};
use i_slint_core::items::Opacity;
use i_slint_core::window::WindowInner;
use slint::ComponentHandle;
use std::fmt::Write as _;
use std::ops::ControlFlow;

const DIR: &str = "/run/nuubos/studio";
const MAX_PARTS: usize = 3000;

fn faded(item: &ItemRc) -> bool {
    let mut cur = item.clone();
    let mut opacity = 1.0f32;
    loop {
        if let Some(o) = cur.downcast::<Opacity>() {
            opacity *= o.as_pin_ref().opacity();
        }
        match cur.parent_item(ParentItemTraversalMode::StopAtPopups) {
            Some(p) => cur = p,
            None => break,
        }
    }
    opacity < 0.05
}

fn escape(s: &str) -> String {
    s.chars()
        .filter(|c| !c.is_control())
        .flat_map(|c| match c {
            '"' => vec!['\\', '"'],
            '\\' => vec!['\\', '\\'],
            c => vec![c],
        })
        .collect()
}

pub fn write_map(ui: &HomeWindow) {
    let window = ui.window();
    let size = window.size();
    let scale = window.scale_factor();
    let root = ItemRc::new_root(WindowInner::from_pub(window).component());
    let mut parts = String::new();
    let mut n = 0usize;
    root.visit_descendants(|item| {
        if n >= MAX_PARTS {
            return ControlFlow::Break(());
        }
        let Some(id) = item.accessible_string_property(AccessibleStringProperty::Id) else {
            return ControlFlow::Continue(());
        };
        let Some(part) = id.strip_prefix("t:") else {
            return ControlFlow::Continue(());
        };
        if !item.is_visible() || faded(item) {
            return ControlFlow::Continue(());
        }
        let g = item.geometry();
        if g.size.width < 1.0 || g.size.height < 1.0 {
            return ControlFlow::Continue(());
        }
        let p = item.map_to_window(g.origin);
        let (w, h) = (size.width as f32 / scale, size.height as f32 / scale);
        /* Off the window: a part of a page scrolled or slid away. */
        if p.x >= w || p.y >= h || p.x + g.size.width <= 0.0 || p.y + g.size.height <= 0.0 {
            return ControlFlow::Continue(());
        }
        if n > 0 {
            parts.push(',');
        }
        let _ = write!(
            parts,
            "{{\"p\":\"{}\",\"x\":{:.1},\"y\":{:.1},\"w\":{:.1},\"h\":{:.1}}}",
            escape(part),
            p.x,
            p.y,
            g.size.width,
            g.size.height
        );
        n += 1;
        ControlFlow::Continue(())
    });
    /* The system on screen: the Studio offers its own pictures for it. */
    let (sys, sys_name) = crate::library::system_on_screen(ui);
    let json = format!(
        "{{\"w\":{},\"h\":{},\"scale\":{:.3},\"screen\":\"{}\",\"page\":\"{}\",\"system\":\"{}\",\"system_name\":\"{}\",\"parts\":[{}]}}\n",
        size.width,
        size.height,
        scale,
        screen(ui),
        page(ui),
        escape(&sys),
        escape(&sys_name),
        parts
    );
    let _ = std::fs::create_dir_all(DIR);
    let tmp = format!("{DIR}/.map.json.tmp");
    if std::fs::write(&tmp, json).is_ok() {
        let _ = std::fs::rename(&tmp, format!("{DIR}/map.json"));
    }
}

/* The theme page (screens.<page>) Home shows: the Studio adds elements
 * there. Same order as home.slint's theme-bars-now. */
fn page(ui: &HomeWindow) -> &'static str {
    if ui.get_user_picker_open() || ui.get_find_open() || ui.get_home_sheet_open() && !ui.get_start_sheet_open() {
        ""
    } else if ui.get_details_page() {
        "game_details"
    } else if ui.get_settings_open() {
        ""
    } else if ui.get_start_sheet_open() {
        "start_game"
    } else if ui.get_library_open() {
        "game_list"
    } else {
        "home"
    }
}

/* Which screen is shown, for the page's titles and its screen picker. */
fn screen(ui: &HomeWindow) -> &'static str {
    if ui.get_user_picker_open() {
        "login"
    } else if ui.get_settings_open() {
        "settings"
    } else {
        "home"
    }
}
