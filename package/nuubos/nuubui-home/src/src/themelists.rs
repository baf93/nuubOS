/* The theme's Home engine (docs/dev/theming.md "Home engine"): a free
 * layout of Home with lists of its own instead of nuubOS's rows. Each list
 * has a source (recent, systems, collections, apps, or the games of a
 * system / collection, also of the card focused in another list), a layout
 * (carousel, grid, list, wheel, hero, shelf) and cards drawn by nuubOS or by
 * the theme's template. The d-pad moves inside the focused list and, at its
 * edge, to the list beside it (the theme's `nav`, else the nearest one in
 * that direction). The focused card is Home's focused card for everything
 * else (Confirm, Details, the theme's game texts). */

use crate::{HomeCard, HomeWindow, ThemeEl, ThemeList};
use slint::{Model, ModelRc, VecModel};
use std::cell::RefCell;
use std::rc::Rc;

/* Layouts, as ThemeList.layout. */
pub const CAROUSEL: i32 = 0;
pub const GRID: i32 = 1;
pub const LIST: i32 = 2;
pub const WHEEL: i32 = 3;
pub const HERO: i32 = 4;
pub const SHELF: i32 = 5;

/* Covers decoded around the focus of a games list. */
const COVER_AROUND: usize = 14;

#[derive(Clone, Default, Debug)]
pub struct ListSpec {
    pub id: String,
    pub bind: String,
    /* games: "system:<id>", "collection:<id>" or "follow:<list id>". */
    pub scope: String,
    pub layout: i32,
    pub x: f32,
    pub y: f32,
    pub w: f32,
    pub h: f32,
    /* Card size (0 = from the layout). */
    pub iw: f32,
    pub ih: f32,
    pub gap: f32,
    pub cols: i32,
    pub scale: f32,
    pub ring: bool,
    /* false: nuubOS's cards without cover art (list key covers). */
    pub covers: bool,
    pub center: Option<bool>,
    pub vertical: bool,
    pub wrap: Option<bool>,
    /* up, down, left, right: ids of the lists beside it. */
    pub nav: [String; 4],
    pub tmpl: Vec<ThemeEl>,
    /* The window's size (0 = unknown): a list that reaches the screen's
     * edge may show part of the next card there, any other one shows
     * whole cards only. */
    pub screen: (f32, f32),
}

/* What a list draws with, worked out from its spec. */
#[derive(Clone, Copy, Default, Debug, PartialEq)]
pub struct Fit {
    pub iw: f32,
    pub ih: f32,
    pub cols: i32,
    pub gap: f32,
    /* Whole cards along the list (0 = it keeps the focus centred). */
    pub per: i32,
    /* Room at the list's edges for the focus ring and the zoom. */
    pub pad: f32,
    /* The card template's scale, across and down. */
    pub kx: f32,
    pub ky: f32,
}

/* Focus ring outside the card (home.slint HomeFocusRing). */
const RING: f32 = 8.0;

impl ListSpec {
    pub fn layout_of(name: &str) -> i32 {
        match name {
            "grid" => GRID,
            "list" => LIST,
            "wheel" => WHEEL,
            "hero" => HERO,
            "shelf" => SHELF,
            _ => CAROUSEL,
        }
    }
    /* The card size the layout gives when the theme sets none. */
    fn card(&self, u: f32) -> (f32, f32, i32, f32, f32) {
        let gap = self.gap;
        let cols = if self.cols > 0 { self.cols } else { 4 };
        let (w, h) = match self.layout {
            GRID => {
                let w = ((self.w - gap * (cols - 1) as f32) / cols as f32).max(24.0);
                (w, w * 1.33)
            }
            LIST => (self.w, 56.0 * u),
            WHEEL => (self.w * 0.6, (self.h / 7.0).max(24.0)),
            HERO => ((self.w - 2.0 * RING).max(24.0), (self.h - 2.0 * RING).max(24.0)),
            _ if self.vertical => (self.w, 56.0 * u),
            _ => {
                let h = self.h * 0.9;
                (h * 0.75, h)
            }
        };
        let mut iw = if self.iw > 0.0 { self.iw } else { w };
        let mut ih = if self.ih > 0.0 { self.ih } else { h };
        let (mut kx, mut ky) = (1.0, 1.0);
        /* A theme's card size never spills out of its list (a square
         * screen gives a % wide list less room): shrunk, same shape. The
         * room keeps the focus zoom and its ring inside (home.slint pad). */
        if self.iw > 0.0 && self.ih > 0.0 {
            let ring = 16.0;
            let k = match self.layout {
                GRID if self.cols > 0 => (self.w - ring - gap * (self.cols - 1) as f32) / self.cols as f32 / (iw * self.scale.max(1.0)),
                LIST if self.words() => (self.w - self.side()) / iw,
                LIST | WHEEL => (self.w - ring) / (iw * self.scale.max(1.0)),
                _ if self.vertical => (self.w - ring) / (iw * self.scale.max(1.0)),
                _ => (self.h - ring) / (ih * self.scale.max(1.0)),
            };
            /* Rows of words fill their list, aligned with what is around. */
            if k > 0.0 && (k < 1.0 || self.layout == LIST && self.words()) {
                /* nuubOS's tiles in a low list keep their width: their
                 * names need it. */
                if !self.tiles() {
                    iw *= k;
                    kx = k;
                }
                /* Rows of words: narrower, never lower. Shrunk whole, their
                 * text was unreadable on a square screen (2026-12-26). */
                if !(self.layout == LIST && self.words()) {
                    ih *= k;
                    ky = k;
                }
            }
        }
        /* A grid fits as many columns as its card size allows. */
        let cols = if self.layout == GRID && self.cols <= 0 {
            (((self.w + gap) / (iw + gap)).floor() as i32).max(1)
        } else {
            cols
        };
        (iw, ih, cols, kx, ky)
    }
    /* Room a list of rows keeps beside them: for the ring, else for the
     * mark of the chosen row (home.slint led). */
    fn side(&self) -> f32 {
        if self.ring { 2.0 * RING } else { 8.0 }
    }
    /* nuubOS's own tiles across: they take any width. */
    fn tiles(&self) -> bool {
        self.across() && self.tmpl.is_empty() && !matches!(self.bind.as_str(), "games" | "recent")
    }
    /* A template of words and shapes only (or none: nuubOS's rows). */
    fn words(&self) -> bool {
        self.tmpl.iter().all(|e| e.kind == "text" || e.kind == "rect")
    }
    /* The card, its gap and how many whole ones the list shows. A card cut
     * in half in the middle of the screen looks broken (the user
     * 2026-12-26): the spare room goes into the tiles or between the
     * cards, and home.slint scrolls by whole cards. */
    pub fn fit(&self, u: f32) -> Fit {
        let (iw, ih, cols, kx, ky) = self.card(u);
        let zoom = (self.scale - 1.0).max(0.0) / 2.0;
        let mut f = Fit { iw, ih, cols, gap: self.gap, per: 0, pad: RING, kx, ky };
        if self.center.unwrap_or(matches!(self.layout, WHEEL | HERO)) || matches!(self.layout, WHEEL | HERO) {
            return f;
        }
        let across = self.across();
        f.pad = (if self.ring || across || self.layout == GRID { RING } else { 4.0 }) + zoom * (if across { iw } else { ih });
        let (span, one, end) = if across {
            (self.w - 2.0 * f.pad, iw, self.screen.0 > 0.0 && self.x + self.w >= self.screen.0 - 1.0)
        } else {
            (self.h - 2.0 * f.pad, ih, false)
        };
        /* The next card starts outside, beyond the room of the ring. */
        if !end && self.layout != GRID && !(self.layout == LIST && self.words()) {
            f.gap = f.gap.max(f.pad + 1.0);
        }
        let whole = |span: f32, one: f32| (((span + f.gap) / (one + f.gap) + 0.01).floor() as i32).max(1);
        f.per = whole(span, one);
        if self.layout == GRID || end {
            return f;
        }
        /* nuubOS's tiles take any width; covers and the theme's own
         * cards keep theirs. */
        if across && self.tiles() {
            let wide = |n: i32| (span - f.gap * (n - 1) as f32) / n as f32;
            let n = f.per + 1;
            if wide(n) >= one * 0.8 {
                f.per = n;
            }
            f.iw = wide(f.per);
            return f;
        }
        /* nuubOS's rows: a little lower when one more fits that way. */
        if !across && self.tmpl.is_empty() {
            let n = f.per + 1;
            let h = (span - f.gap * (n - 1) as f32) / n as f32;
            if h >= one * 0.85 {
                f.per = n;
                f.ih = h;
                return f;
            }
        }
        if f.per > 1 {
            f.gap += ((span + f.gap - f.per as f32 * (one + f.gap)) / (f.per - 1) as f32).max(0.0);
        } else {
            /* One at a time: the next one waits outside. */
            f.gap = f.gap.max(span + f.pad - one);
        }
        f
    }
    fn across(&self) -> bool {
        matches!(self.layout, CAROUSEL | HERO | SHELF) && !self.vertical
    }
}

struct Live {
    spec: ListSpec,
    cards: Vec<HomeCard>,
    /* games lists: the scope on screen / asked for. */
    scope: String,
    focus: usize,
    first: usize,
    items: Rc<VecModel<HomeCard>>,
    tmpl: ModelRc<ThemeEl>,
    fit: Fit,
}

impl Live {
    /* Cards on each side of the focus that may come in sight. */
    fn around(&self) -> usize {
        let (span, one) = if self.spec.across() { (self.spec.w, self.fit.iw + self.fit.gap) } else { (self.spec.h, self.fit.ih + self.fit.gap) };
        let seen = match self.spec.layout {
            WHEEL => 6,
            HERO => 1,
            _ if one > 0.0 => (span / one).ceil().clamp(1.0, 40.0) as usize,
            _ => 12,
        };
        (seen + 2) * if self.spec.layout == GRID { self.fit.cols.max(1) as usize } else { 1 }
    }
}

/* A list's card template scaled with its card. */
fn scaled(tmpl: &[ThemeEl], f: &Fit) -> Vec<ThemeEl> {
    tmpl.iter().map(|e| {
        let mut e = e.clone();
        e.x *= f.kx; e.w *= f.kx;
        e.y *= f.ky; e.h *= f.ky;
        e.size *= f.ky; e.radius *= f.ky; e.border_w *= f.ky; e.shadow *= f.ky;
        e
    }).collect()
}

#[derive(Default)]
struct Engine {
    lists: Vec<Live>,
    active: usize,
    model: Option<Rc<VecModel<ThemeList>>>,
    /* The games / systems list used last (game.* / system.* elements). */
    last_games: Option<usize>,
    last_systems: Option<usize>,
}

thread_local! {
    static ENGINE: RefCell<Engine> = RefCell::new(Engine::default());
}

/* A row of Home as the theme's lists show it: the focus, how far from it a
 * card gets its pictures (-1 = no list shows this row), and how many cover
 * previews a card draws (only nuubOS's rows of systems and collections do,
 * one: ThemeRowCard). */
pub fn row_window(bind: &str) -> (i32, i32, usize) {
    ENGINE.with(|e| {
        let e = e.borrow();
        let lists: Vec<&Live> = e.lists.iter().filter(|l| l.spec.bind == bind).collect();
        let Some(l) = lists.first() else { return (0, -1, 0) };
        let previews = lists.iter().any(|l| l.spec.covers && l.spec.tmpl.is_empty() && (matches!(l.spec.layout, LIST | WHEEL) || (l.spec.layout == CAROUSEL && l.spec.vertical)));
        (l.focus as i32, if lists.len() > 1 { i32::MAX } else { COVER_AROUND as i32 }, usize::from(previews))
    })
}

pub fn active() -> bool {
    ENGINE.with(|e| !e.borrow().lists.is_empty())
}

/* The theme's lists of Home (themes.rs, at every apply / relayout);
 * empty = nuubOS's rows. Focus and loaded games survive a relayout of
 * the same lists. */
pub fn configure(ui: &HomeWindow, specs: Vec<ListSpec>, u: f32) {
    let on = !specs.is_empty();
    ENGINE.with(|e| {
        let mut e = e.borrow_mut();
        let old: Vec<Live> = std::mem::take(&mut e.lists);
        for spec in specs {
            let fit = spec.fit(u);
            let tmpl = ModelRc::new(VecModel::from(scaled(&spec.tmpl, &fit)));
            let prev = old.iter().find(|l| l.spec.id == spec.id && l.spec.bind == spec.bind && l.spec.scope == spec.scope);
            e.lists.push(Live {
                cards: prev.map(|p| p.cards.clone()).unwrap_or_default(),
                scope: prev.map(|p| p.scope.clone()).unwrap_or_default(),
                focus: prev.map(|p| p.focus).unwrap_or(0),
                first: 0,
                items: Rc::new(VecModel::default()),
                tmpl,
                fit,
                spec,
            });
        }
        /* The focus stays on the same list across a re-layout; a new
         * set of lists starts on the first one (the theme's order). */
        let was = old.get(e.active).map(|l| l.spec.id.clone());
        e.active = was.and_then(|id| e.lists.iter().position(|l| l.spec.id == id)).unwrap_or(0);
        /* Start on the first list that is not a follower. */
        if !old.is_empty() && e.lists.is_empty() {
            e.active = 0;
        }
        e.model = None;
    });
    ui.set_theme_engine(on);
    ENGINE.with(|e| { let mut e = e.borrow_mut(); e.last_games = None; e.last_systems = None; });
    if on {
        refresh(ui);
    } else {
        ui.set_theme_lists(ModelRc::default());
        ui.set_theme_focus_valid(false);
    }
}

fn home_model(ui: &HomeWindow, bind: &str) -> Option<ModelRc<HomeCard>> {
    match bind {
        "recent" => Some(ui.get_home_recent()),
        "systems" => Some(ui.get_home_systems()),
        "collections" => Some(ui.get_home_collections()),
        "apps" => Some(ui.get_home_apps()),
        _ => None,
    }
}

/* The scope a games list wants now ("" = nothing to show). */
fn wanted_scope(lists: &[Live], i: usize) -> String {
    let s = &lists[i].spec.scope;
    if let Some(src) = s.strip_prefix("follow:") {
        let Some(l) = lists.iter().find(|l| l.spec.id == src) else { return String::new() };
        return match l.cards.get(l.focus) {
            Some(c) if c.kind == crate::library::KIND_SYSTEM => format!("system:{}", c.key),
            Some(c) if c.kind == crate::library::KIND_COLLECTION => format!("collection:{}", c.key),
            _ => String::new(),
        };
    }
    s.clone()
}

/* Home's models changed (library.rs build_home) or a list's games
 * arrived: every list again from its source. */
pub fn refresh(ui: &HomeWindow) {
    if !active() {
        return;
    }
    let mut fetch = vec![];
    ENGINE.with(|e| {
        let mut e = e.borrow_mut();
        let n = e.lists.len();
        for i in 0..n {
            let bind = e.lists[i].spec.bind.clone();
            if let Some(m) = home_model(ui, &bind) {
                let cards: Vec<HomeCard> = m.iter().collect();
                let l = &mut e.lists[i];
                l.cards = cards;
                l.focus = l.focus.min(l.cards.len().saturating_sub(1));
            }
        }
        /* games lists after the others: a follower reads its source. */
        for i in 0..n {
            if e.lists[i].spec.bind != "games" {
                continue;
            }
            let want = wanted_scope(&e.lists, i);
            if want != e.lists[i].scope {
                let l = &mut e.lists[i];
                l.scope = want.clone();
                l.cards.clear();
                l.focus = 0;
                if !want.is_empty() {
                    fetch.push(want);
                }
            }
        }
    });
    for scope in fetch {
        crate::library::fetch_scope_cards(ui, scope, games_arrived);
    }
    publish(ui);
}

fn games_arrived(ui: &HomeWindow, scope: String, cards: Vec<HomeCard>) {
    ENGINE.with(|e| {
        for l in e.borrow_mut().lists.iter_mut() {
            if l.spec.bind == "games" && l.scope == scope {
                l.cards = cards.clone();
                l.focus = l.focus.min(l.cards.len().saturating_sub(1));
            }
        }
    });
    publish(ui);
}

/* Decoded covers: the games lists showing one of them take it. */
pub fn covers_arrived(ui: &HomeWindow, paths: &std::collections::HashSet<String>) {
    let hit = ENGINE.with(|e| {
        e.borrow().lists.iter().any(|l| l.spec.bind == "games" && l.cards.iter().any(|c| paths.contains(c.cover_path.as_str())))
    });
    if hit {
        publish(ui);
    }
}

/* All the covers went, or may be asked for again. */
pub fn covers_changed(ui: &HomeWindow) {
    if active() {
        publish(ui);
    }
}

/* Covers the engine shows (library.rs keeps them in its cache). */
pub fn cover_paths() -> Vec<String> {
    ENGINE.with(|e| {
        let e = e.borrow();
        e.lists
            .iter()
            .filter(|l| l.spec.bind == "games")
            .flat_map(|l| {
                let lo = l.focus.saturating_sub(COVER_AROUND);
                l.cards.iter().skip(lo).take(COVER_AROUND * 2 + 1).map(|c| c.cover_path.to_string())
            })
            .collect()
    })
}

/* The lists as Slint draws them: each list's window of cards, its focus. */
fn publish(ui: &HomeWindow) {
    let rows: Vec<ThemeList> = ENGINE.with(|e| {
        let mut e = e.borrow_mut();
        let active = e.active;
        /* Lists another one follows (scope "follow:<id>"): their chosen
         * card stays marked while the focus is elsewhere. */
        let led: Vec<String> = e.lists.iter().filter_map(|l| l.spec.scope.strip_prefix("follow:").map(str::to_owned)).collect();
        let mut rows = vec![];
        for (i, l) in e.lists.iter_mut().enumerate() {
            let len = l.cards.len();
            /* Cards given to Slint (a system may have thousands): a screen
             * of them before and after the focus and two more, so a page
             * slides too. Each one costs at every picture: 65 were 53
             * pictures a second (Lounge, 2026-12-26). */
            let around = l.around();
            let cols = if l.spec.layout == GRID { l.fit.cols.max(1) as usize } else { 1 };
            let first = l.focus.saturating_sub(around) / cols * cols;
            let last = (l.focus + around + 1).min(len);
            let games = l.spec.bind == "games";
            let window: Vec<HomeCard> = l.cards[first.min(len)..last]
                .iter()
                .enumerate()
                .map(|(k, c)| {
                    let at = first + k;
                    if games && at.abs_diff(l.focus) <= COVER_AROUND {
                        crate::library::with_cover(ui, c.clone())
                    } else {
                        c.clone()
                    }
                })
                .collect();
            move_window(&l.items, l.first, first, window);
            l.first = first;
            let center = l.spec.center.unwrap_or(matches!(l.spec.layout, WHEEL | HERO));
            rows.push(ThemeList {
                id: l.spec.id.clone().into(),
                x: l.spec.x,
                y: l.spec.y,
                w: l.spec.w,
                h: l.spec.h,
                layout: l.spec.layout,
                iw: l.fit.iw,
                ih: l.fit.ih,
                gap: l.fit.gap,
                per: l.fit.per,
                pad: l.fit.pad,
                cols: l.fit.cols,
                focus: l.focus as i32,
                first: first as i32,
                count: len as i32,
                active: i == active,
                scale: l.spec.scale,
                ring: l.spec.ring,
                covers: l.spec.covers,
                led: led.contains(&l.spec.id),
                center,
                vertical: l.spec.vertical,
                items: ModelRc::from(l.items.clone()),
                tmpl: l.tmpl.clone(),
            });
        }
        rows
    });
    let model = ENGINE.with(|e| e.borrow().model.clone());
    match model {
        Some(m) if m.row_count() == rows.len() => {
            /* Only the lists that changed: all their cards are looked at. */
            for (i, r) in rows.into_iter().enumerate() {
                if m.row_data(i).is_none_or(|o| o != r) { m.set_row_data(i, r); }
            }
        }
        _ => {
            let m = Rc::new(VecModel::from(rows));
            ENGINE.with(|e| e.borrow_mut().model = Some(m.clone()));
            ui.set_theme_lists(ModelRc::from(m));
        }
    }
    crate::library::follow_background(ui);
    let bind = ENGINE.with(|e| { let e = e.borrow(); e.lists.get(e.active).map(|l| l.spec.bind.clone()).unwrap_or_default() });
    ui.set_theme_active_bind(bind.into());
    match focused(ui) {
        Some(c) => {
            /* game.* / system.* while the focus is on an app or a
             * collection: the chosen card of the games (recent) / systems
             * list used last, else of the first one (the user 2026-12-24:
             * Kapow's balloon went empty). */
            let (g, sy) = ENGINE.with(|e| {
                let mut e = e.borrow_mut();
                let a = e.active;
                let kind_of = |l: &Live| l.cards.get(l.focus).map(|c| c.kind);
                if e.lists.get(a).and_then(kind_of) == Some(0) { e.last_games = Some(a); }
                if e.lists.get(a).and_then(kind_of) == Some(3) { e.last_systems = Some(a); }
                let pick = |last: Option<usize>, kind: i32| last.filter(|&i| e.lists.get(i).and_then(kind_of) == Some(kind))
                    .or_else(|| e.lists.iter().position(|l| kind_of(l) == Some(kind)))
                    .and_then(|i| e.lists[i].cards.get(e.lists[i].focus).cloned());
                (pick(e.last_games, 0), pick(e.last_systems, 3))
            });
            ui.set_theme_game_ok(g.is_some());
            if let Some(g) = g { ui.set_theme_game_card(g); }
            ui.set_theme_sys_ok(sy.is_some());
            if let Some(sy) = sy { ui.set_theme_sys_card(sy); }
            ui.set_theme_focus_card(c);
            ui.set_theme_focus_valid(true);
        }
        None => ui.set_theme_focus_valid(false),
    }
}

/* The cards of a list from `first` on in place of those from `was` on: the
 * ones in both stay the same items of Slint (they slide, nothing is built
 * again), the others are given to the new cards. */
pub fn move_window(items: &VecModel<HomeCard>, was: usize, first: usize, cards: Vec<HomeCard>) {
    let kept = |i: usize, at: usize| items.row_data(at).zip(cards.get(i)).is_some_and(|(o, c)| o.key == c.key);
    if first > was && kept(0, first - was) {
        for _ in 0..first - was { items.remove(0); }
    } else if first < was && kept(was - first, 0) {
        for c in cards[..was - first].iter().rev() { items.insert(0, c.clone()); }
    }
    while items.row_count() > cards.len() { items.remove(items.row_count() - 1); }
    for (k, c) in cards.into_iter().enumerate() {
        match items.row_data(k) {
            None => items.push(c),
            Some(o) if !same(&o, &c) => items.set_row_data(k, c),
            _ => {}
        }
    }
}

fn same(a: &HomeCard, b: &HomeCard) -> bool {
    a.key == b.key && a.title == b.title && a.has_cover == b.has_cover && a.detail == b.detail
        && a.cover_path == b.cover_path && a.available == b.available && a.tag1 == b.tag1
        && a.p0 == b.p0 && a.previews == b.previews
}

/* The card Confirm / Details act on. */
pub fn focused(_ui: &HomeWindow) -> Option<HomeCard> {
    ENGINE.with(|e| {
        let e = e.borrow();
        let l = e.lists.get(e.active)?;
        l.cards.get(l.focus).cloned()
    })
}

/* The card whose system is on screen: the focused one, or in a list
 * that follows another (scope follow:<id>) the card it follows, so a
 * system's background stays while its games are browsed. */
pub fn focused_owner(_ui: &HomeWindow) -> Option<HomeCard> {
    ENGINE.with(|e| {
        let e = e.borrow();
        let l = e.lists.get(e.active)?;
        if let Some(src) = l.spec.scope.strip_prefix("follow:") {
            if let Some(f) = e.lists.iter().find(|x| x.spec.id == src) {
                return f.cards.get(f.focus).cloned();
            }
        }
        l.cards.get(l.focus).cloned()
    })
}

/* d-pad on the engine's Home: true when the focus moved. */
pub fn move_focus(ui: &HomeWindow, action: &str) -> bool {
    let dir = match action {
        "menu_up" => 0,
        "menu_down" => 1,
        "menu_left" => 2,
        "menu_right" => 3,
        _ => return false,
    };
    let moved = ENGINE.with(|e| {
        let mut e = e.borrow_mut();
        let a = e.active;
        let Some(l) = e.lists.get_mut(a) else { return false };
        let len = l.cards.len();
        let step: Option<i64> = if len == 0 {
            None
        } else if l.spec.layout == GRID {
            let cols = l.fit.cols.max(1) as i64;
            let f = l.focus as i64;
            match dir {
                0 if f - cols >= 0 => Some(-cols),
                1 if f + cols < len as i64 => Some(cols),
                /* the last row, short: down goes to its last card */
                1 if (f / cols) < ((len as i64 - 1) / cols) => Some(len as i64 - 1 - f),
                2 if f % cols > 0 => Some(-1),
                3 if f % cols < cols - 1 && f + 1 < len as i64 => Some(1),
                _ => None,
            }
        } else {
            let along = if l.spec.across() { [2, 3] } else { [0, 1] };
            if dir == along[0] {
                Some(-1)
            } else if dir == along[1] {
                Some(1)
            } else {
                None
            }
        };
        if let Some(s) = step {
            /* A list that leads somewhere in this direction goes there at
             * its edge instead of wrapping round (Terminal's systems used
             * to trap the focus). */
            let wrap = l.spec.wrap.unwrap_or(l.spec.layout == WHEEL) && l.spec.nav[dir].is_empty();
            let next = l.focus as i64 + s;
            let next = if (0..len as i64).contains(&next) {
                Some(next as usize)
            } else if wrap && s.abs() == 1 {
                Some(next.rem_euclid(len as i64) as usize)
            } else {
                None
            };
            if let Some(n) = next {
                l.focus = n;
                return true;
            }
        }
        /* At the edge: the list beside it. */
        match neighbour(&e.lists, a, dir) {
            Some(n) => {
                e.active = n;
                true
            }
            None => false,
        }
    });
    if moved {
        crate::library::refresh_theme_rows(ui);
        /* A follower list shows the games of the new focus. */
        refresh(ui);
    }
    moved
}

/* L1/R1 on an engine Home (2026-12-24, "reaching Moonlight or Steam Link
 * is awful"): the previous or next list in reading order (top to bottom,
 * then left to right), wrapping round, so every list is a press or two
 * away whatever the theme's d-pad paths are. Empty lists are passed over. */
pub fn jump_list(ui: &HomeWindow, delta: i32) -> bool {
    let moved = ENGINE.with(|e| {
        let mut e = e.borrow_mut();
        let mut order: Vec<usize> = (0..e.lists.len()).filter(|&i| !e.lists[i].cards.is_empty()).collect();
        if order.len() < 2 {
            return false;
        }
        /* Lists on about the same row (centres within a quarter of the
         * shorter one) read left to right. */
        order.sort_by(|&a, &b| {
            let (la, lb) = (&e.lists[a].spec, &e.lists[b].spec);
            let (ya, yb) = (la.y + la.h / 2.0, lb.y + lb.h / 2.0);
            let tol = la.h.min(lb.h) / 4.0;
            if (ya - yb).abs() <= tol {
                la.x.total_cmp(&lb.x)
            } else {
                ya.total_cmp(&yb)
            }
        });
        let at = order.iter().position(|&i| i == e.active).unwrap_or(0) as i32;
        let next = order[(at + delta).rem_euclid(order.len() as i32) as usize];
        if next == e.active {
            return false;
        }
        e.active = next;
        true
    });
    if moved {
        refresh(ui);
    }
    moved
}

/* L2/R2: a screen of cards back or forward in the focused list, stopping
 * at its first or last card (a long Recently Played no longer stands
 * between the focus and the list beside it). */
pub fn page_list(ui: &HomeWindow, delta: i32) -> bool {
    let moved = ENGINE.with(|e| {
        let mut e = e.borrow_mut();
        let a = e.active;
        let Some(l) = e.lists.get_mut(a) else { return false };
        let len = l.cards.len();
        if len < 2 {
            return false;
        }
        let across = l.spec.across();
        let (span, item) = if across { (l.spec.w, l.fit.iw + l.fit.gap) } else { (l.spec.h, l.fit.ih + l.fit.gap) };
        let cols = if l.spec.layout == GRID { l.fit.cols.max(1) as usize } else { 1 };
        let per = if item > 0.0 { (span / item).floor().max(1.0) as usize } else { 1 } * cols;
        let next = if delta < 0 { l.focus.saturating_sub(per) } else { (l.focus + per).min(len - 1) };
        if next == l.focus {
            return false;
        }
        l.focus = next;
        true
    });
    if moved {
        crate::library::refresh_theme_rows(ui);
        refresh(ui);
    }
    moved
}

fn neighbour(lists: &[Live], from: usize, dir: usize) -> Option<usize> {
    let me = &lists[from];
    /* A named neighbour; an empty one (no collections yet) is passed
     * over in the same direction, so the focus never lands on nothing. */
    let mut named = me.spec.nav[dir].clone();
    let mut hops = 0;
    while !named.is_empty() && hops < lists.len() {
        let Some(i) = lists.iter().position(|l| l.spec.id == named) else { break };
        if !lists[i].cards.is_empty() {
            return Some(i);
        }
        named = lists[i].spec.nav[dir].clone();
        hops += 1;
    }
    if !me.spec.nav[dir].is_empty() && named.is_empty() {
        return None;
    }
    let c = |l: &Live| (l.spec.x + l.spec.w / 2.0, l.spec.y + l.spec.h / 2.0);
    let (mx, my) = c(me);
    let mut best: Option<(f32, usize)> = None;
    for (i, l) in lists.iter().enumerate() {
        if i == from || l.cards.is_empty() {
            continue;
        }
        let (x, y) = c(l);
        let (dx, dy) = (x - mx, y - my);
        /* Along the direction and how far off to the side. */
        let (along, side) = match dir {
            0 => (-dy, dx.abs()),
            1 => (dy, dx.abs()),
            2 => (-dx, dy.abs()),
            _ => (dx, dy.abs()),
        };
        if along <= 1.0 {
            continue;
        }
        let score = along + side * 2.0;
        if best.is_none_or(|(s, _)| score < s) {
            best = Some((score, i));
        }
    }
    best.map(|(_, i)| i)
}

/* ------------------------------------------------------------------ */
/* A system's games by the engine (theming.md "Game list engine")     */
/* ------------------------------------------------------------------ */

/* The game list keeps library.rs's state (library-games, library-index:
 * Confirm, Details, covers and L1/R1 work unchanged); the engine gives
 * its layout, its card and how the d-pad moves through it. */
thread_local! {
    static LIBRARY: RefCell<Option<(ListSpec, i32)>> = const { RefCell::new(None) };
}

pub fn library_active() -> bool {
    LIBRARY.with(|l| l.borrow().is_some())
}

pub fn configure_library(ui: &HomeWindow, spec: Option<ListSpec>, u: f32) {
    let Some(spec) = spec else {
        LIBRARY.with(|l| *l.borrow_mut() = None);
        ui.set_theme_library_on(false);
        return;
    };
    let fit = spec.fit(u);
    let tmpl = scaled(&spec.tmpl, &fit);
    let center = spec.center.unwrap_or(matches!(spec.layout, WHEEL | HERO));
    ui.set_theme_library(ThemeList {
        id: spec.id.clone().into(),
        x: spec.x, y: spec.y, w: spec.w, h: spec.h,
        layout: spec.layout,
        iw: fit.iw, ih: fit.ih,
        gap: fit.gap,
        per: fit.per,
        pad: fit.pad,
        cols: fit.cols,
        focus: 0, first: 0, count: 0,
        active: true,
        scale: spec.scale,
        ring: spec.ring,
        covers: spec.covers,
        led: false,
        center,
        vertical: spec.vertical,
        items: ModelRc::default(),
        tmpl: ModelRc::new(VecModel::from(tmpl)),
    });
    ui.set_theme_library_on(true);
    LIBRARY.with(|l| *l.borrow_mut() = Some((spec, fit.cols)));
}

/* The index the d-pad goes to in the game list (None: it stays). */
pub fn library_step(action: &str, focus: i32, len: i32) -> Option<i32> {
    LIBRARY.with(|l| {
        let l = l.borrow();
        let (spec, cols) = l.as_ref()?;
        if len <= 0 {
            return None;
        }
        let dir = match action {
            "menu_up" => 0,
            "menu_down" => 1,
            "menu_left" => 2,
            "menu_right" => 3,
            _ => return None,
        };
        let step = if spec.layout == GRID {
            let c = (*cols).max(1);
            match dir {
                0 => -c,
                1 if focus + c < len => c,
                1 if focus / c < (len - 1) / c => len - 1 - focus,
                1 => return None,
                2 if focus % c > 0 => -1,
                3 if focus % c < c - 1 => 1,
                _ => return None,
            }
        } else {
            let along = if spec.across() { [2, 3] } else { [0, 1] };
            if dir == along[0] { -1 } else if dir == along[1] { 1 } else { return None }
        };
        let next = focus + step;
        if (0..len).contains(&next) {
            Some(next)
        } else if spec.wrap.unwrap_or(spec.layout == WHEEL) && step.abs() == 1 {
            Some(next.rem_euclid(len))
        } else {
            None
        }
    })
}

/* The covers to decode around the focus (library.rs grid_window). */
pub fn library_window(focus: i32) -> (usize, usize) {
    let lo = (focus.max(0) as usize).saturating_sub(COVER_AROUND);
    (lo, focus.max(0) as usize + COVER_AROUND + 1)
}
