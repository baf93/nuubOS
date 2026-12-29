/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * The on-screen keyboard of nuubOS. There is one: Home (setup, Settings,
 * Find, Files...), the pages of the browser and the terminal all use this
 * file for the keys and the buttons and ui/keyboard.slint for the picture
 * (user, 2026-12-28: there were two, X was Shift in one and deleted in the
 * other). What a key does to the text is the caller's: a string in Home,
 * the input method elsewhere.
 *
 * Buttons: D-pad moves, A presses, B closes, X = Shift, Y = delete,
 * L2/R2 = text cursor, Start = Done (Enter in the terminal).
 */

pub const SHIFT: &str = "⇧";
pub const BACKSPACE: &str = "⌫";
pub const SPACE: &str = "␣";
const NUMBERS: &str = "123";
const SYMBOLS: &str = "#+=";
const LETTERS: &str = "abc";
const ENTER: &str = "↵";
const CTRL: &str = "Ctrl";
const ESC: &str = "Esc";
const TAB: &str = "Tab";
/* Drawn as the translated word. */
const DONE: &str = "\u{1}done";

#[derive(Clone, Copy, PartialEq, Eq, Debug, Default)]
pub enum Kind {
    #[default]
    Text,
    Number,
    Ipv4,
    Dns,
    Terminal,
}

impl Kind {
    pub fn from_name(name: &str) -> Kind {
        match name {
            "number" => Kind::Number,
            "ipv4" => Kind::Ipv4,
            "dns" => Kind::Dns,
            "terminal" => Kind::Terminal,
            _ => Kind::Text,
        }
    }
    fn letters(self) -> bool {
        matches!(self, Kind::Text | Kind::Terminal)
    }
}

#[derive(Clone, PartialEq, Eq, Debug)]
pub enum Out {
    /* Drawn again, nothing for the text. */
    Moved,
    Insert(String),
    Delete,
    /* The text cursor, one character left (-1) or right (1). */
    Cursor(i32),
    Done,
    Close,
}

#[derive(Default)]
pub struct Keyboard {
    pub kind: Kind,
    /* 0 letters, 1 numbers, 2 signs and accents. */
    pub page: i32,
    /* The key with the focus: row * 10 + column. */
    pub index: i32,
    pub shift: bool,
    /* Shift locked (Caps Lock). */
    pub caps: bool,
    /* Terminal: Ctrl for the next key. */
    pub ctrl: bool,
    pub layout: String,
}

/* The buttons that belong to the keyboard and not to the page under it,
 * besides the D-pad, A and B. */
pub fn own_button(action: &str) -> bool {
    matches!(action, "settings" | "face_north" | "face_west" | "tab_prev" | "tab_next")
}

impl Keyboard {
    pub fn new(kind: Kind, layout: &str) -> Keyboard {
        Keyboard { kind, layout: layout.to_owned(), ..Keyboard::default() }
    }

    fn rows(&self) -> [Vec<&'static str>; 4] {
        let digits = |bottom| [vec!["1", "2", "3"], vec!["4", "5", "6"], vec!["7", "8", "9"], bottom];
        match self.kind {
            Kind::Number => return digits(vec![BACKSPACE, "0", DONE]),
            Kind::Ipv4 => return digits(vec![".", "0", BACKSPACE, DONE]),
            Kind::Dns => return digits(vec![".", "0", ",", SPACE, BACKSPACE, DONE]),
            _ => {}
        }
        let shell = self.kind == Kind::Terminal;
        match self.page {
            1 => [
                vec!["1", "2", "3", "4", "5", "6", "7", "8", "9", "0"],
                vec!["!", "?", "#", "$", "%", "&", "*", "(", ")", BACKSPACE],
                vec!["+", "=", "[", "]", "{", "}", "<", ">", "\\", "|"],
                if shell {
                    vec![LETTERS, SYMBOLS, CTRL, ESC, TAB, ".", ",", ";", SPACE, ENTER]
                } else {
                    vec![LETTERS, SYMBOLS, ".", ",", "-", "_", ":", ";", SPACE, DONE]
                },
            ],
            2 => [
                vec!["`", "~", "^", "@", "€", "£", "¥", "¢", "°", "§"],
                vec!["\"", "'", "¡", "¿", "«", "»", "·", "¨", "´", BACKSPACE],
                vec!["à", "è", "é", "ì", "ò", "ù", "ç", "ñ", "ä", "ö"],
                if shell {
                    vec![LETTERS, NUMBERS, CTRL, ESC, TAB, "ü", "ß", "ê", SPACE, ENTER]
                } else {
                    vec![LETTERS, NUMBERS, ".", ",", "ü", "ß", "ê", "â", SPACE, DONE]
                },
            ],
            _ => {
                let (r0, r1, r2) = match self.layout.as_str() {
                    "azerty" => (
                        vec!["a", "z", "e", "r", "t", "y", "u", "i", "o", "p"],
                        vec!["q", "s", "d", "f", "g", "h", "j", "k", "l", "m"],
                        vec!["w", "x", "c", "v", "b", "n", ".", "-", "_", BACKSPACE],
                    ),
                    "qwertz" => (
                        vec!["q", "w", "e", "r", "t", "z", "u", "i", "o", "p"],
                        vec!["a", "s", "d", "f", "g", "h", "j", "k", "l", BACKSPACE],
                        vec!["y", "x", "c", "v", "b", "n", "m", ".", "-", "_"],
                    ),
                    _ => (
                        vec!["q", "w", "e", "r", "t", "y", "u", "i", "o", "p"],
                        vec!["a", "s", "d", "f", "g", "h", "j", "k", "l", BACKSPACE],
                        vec!["z", "x", "c", "v", "b", "n", "m", ".", "-", "_"],
                    ),
                };
                let bottom = if shell {
                    vec![SHIFT, NUMBERS, SYMBOLS, CTRL, "/", ":", "|", "'", SPACE, ENTER]
                } else {
                    vec![SHIFT, NUMBERS, SYMBOLS, "@", "/", ":", ";", "'", SPACE, DONE]
                };
                [r0, r1, r2, bottom]
            }
        }
    }

    fn cap(&self, key: &str) -> String {
        if self.shift && self.page == 0 && self.kind.letters() && key.chars().count() == 1 {
            key.to_uppercase()
        } else {
            key.to_owned()
        }
    }

    /* The four rows as drawn; done = "Done", translated. */
    pub fn labels(&self, done: &str) -> [Vec<String>; 4] {
        self.rows().map(|row| {
            row.into_iter()
                .map(|key| match key {
                    DONE => done.to_owned(),
                    CTRL if self.ctrl => "CTRL".into(),
                    _ => self.cap(key),
                })
                .collect()
        })
    }

    /* Under the keys: signs and layout names, nothing to translate. */
    pub fn mode(&self) -> String {
        match (self.kind, self.page) {
            (Kind::Ipv4, _) => "IPv4".into(),
            (Kind::Dns, _) => "DNS".into(),
            (Kind::Number, _) | (_, 1) => "123".into(),
            (_, 2) => "#+=".into(),
            _ => format!("ABC • {}", if self.layout.is_empty() { "QWERTY".into() } else { self.layout.to_uppercase() }),
        }
    }

    /* X changes the case here: the hint is shown. */
    pub fn has_shift(&self) -> bool {
        self.kind.letters() && self.page == 0
    }

    /* off → one capital → Caps Lock → off. */
    fn next_shift(&mut self) {
        if self.has_shift() {
            (self.shift, self.caps) = match (self.shift, self.caps) {
                (false, _) => (true, false),
                (true, false) => (true, true),
                (true, true) => (false, false),
            };
        }
    }

    fn go(&mut self, dx: i32, dy: i32) {
        let row = (self.index.clamp(0, 39) / 10 + dy).rem_euclid(4);
        let len = self.rows()[row as usize].len() as i32;
        let col = ((self.index % 10).min(len - 1) + dx).rem_euclid(len);
        self.index = row * 10 + col;
    }

    fn show(&mut self, page: i32) {
        self.page = page;
        self.index = 0;
        self.shift = false;
        self.caps = false;
    }

    fn enter(&mut self) -> Out {
        if self.kind == Kind::Terminal {
            self.ctrl = false;
            Out::Insert("\r".into())
        } else {
            Out::Done
        }
    }

    fn confirm(&mut self) -> Out {
        let Some(key) = self.rows()[(self.index.clamp(0, 39) / 10) as usize].get((self.index % 10) as usize).copied() else {
            return Out::Moved;
        };
        match key {
            SHIFT => self.next_shift(),
            NUMBERS => self.show(1),
            SYMBOLS => self.show(2),
            LETTERS => self.show(0),
            CTRL => self.ctrl = !self.ctrl,
            BACKSPACE => return Out::Delete,
            DONE | ENTER => return self.enter(),
            ESC => return Out::Insert("\u{1b}".into()),
            TAB => return Out::Insert("\t".into()),
            SPACE => {
                self.ctrl = false;
                return Out::Insert(" ".into());
            }
            _ => {
                let text = self.cap(key);
                /* One capital only, like a phone, unless Caps Lock is on. */
                if !self.caps && key.chars().all(char::is_alphabetic) {
                    self.shift = false;
                }
                if std::mem::take(&mut self.ctrl) {
                    /* Ctrl + a letter (or @ [ \ ] ^ _): the control
                     * character, as a keyboard sends it. */
                    if let Some(c) = text.chars().next().filter(|c| c.is_ascii_alphabetic() || "@[\\]^_".contains(*c)) {
                        return Out::Insert(char::from((c.to_ascii_uppercase() as u8) & 0x1f).to_string());
                    }
                }
                return Out::Insert(text);
            }
        }
        Out::Moved
    }

    /* One button (an action of nuubos-inputd); None: not the keyboard's. */
    pub fn button(&mut self, action: &str) -> Option<Out> {
        match action {
            "menu_up" => self.go(0, -1),
            "menu_down" => self.go(0, 1),
            "menu_left" => self.go(-1, 0),
            "menu_right" => self.go(1, 0),
            "face_north" => self.next_shift(),
            "face_west" => return Some(Out::Delete),
            "tab_prev" => return Some(Out::Cursor(-1)),
            "tab_next" => return Some(Out::Cursor(1)),
            "settings" => return Some(self.enter()),
            "menu_confirm" => return Some(self.confirm()),
            "menu_back" => return Some(Out::Close),
            _ => return None,
        }
        Some(Out::Moved)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const KINDS: [Kind; 5] = [Kind::Text, Kind::Number, Kind::Ipv4, Kind::Dns, Kind::Terminal];

    fn press(k: &mut Keyboard, key: &str) -> Out {
        let rows = k.rows();
        let (r, c) = (0..4)
            .find_map(|r| rows[r].iter().position(|x| *x == key).map(|c| (r, c)))
            .unwrap_or_else(|| panic!("{key} is not on page {}", k.page));
        k.index = (r * 10 + c) as i32;
        k.button("menu_confirm").unwrap()
    }
    fn text(s: &str) -> Out {
        Out::Insert(s.into())
    }

    #[test]
    fn the_buttons_do_the_same_everywhere() {
        for kind in KINDS {
            for page in 0..3 {
                let mut k = Keyboard::new(kind, "qwerty");
                k.page = page;
                assert_eq!(k.button("face_west"), Some(Out::Delete), "{kind:?}");
                assert_eq!(k.button("tab_prev"), Some(Out::Cursor(-1)));
                assert_eq!(k.button("tab_next"), Some(Out::Cursor(1)));
                assert_eq!(k.button("menu_back"), Some(Out::Close));
                assert_eq!(k.button("settings"), Some(if kind == Kind::Terminal { text("\r") } else { Out::Done }));
                assert_eq!(k.button("face_north"), Some(Out::Moved));
                assert_eq!(k.shift, kind.letters() && page == 0);
                assert_eq!(k.button("page_next"), None);
            }
        }
        for a in ["settings", "face_north", "face_west", "tab_prev", "tab_next"] {
            assert!(own_button(a));
        }
    }

    #[test]
    fn shift_one_capital_then_caps_lock_then_off() {
        for kind in [Kind::Text, Kind::Terminal] {
            let mut k = Keyboard::new(kind, "qwerty");
            k.button("face_north");
            assert_eq!(k.labels("Done")[0][0], "Q");
            assert_eq!(press(&mut k, "q"), text("Q"));
            assert_eq!(press(&mut k, "q"), text("q"));
            /* The key does what the button does. */
            press(&mut k, SHIFT);
            press(&mut k, SHIFT);
            assert!(k.caps);
            assert_eq!(press(&mut k, "a"), text("A"));
            assert_eq!(press(&mut k, SPACE), text(" "));
            assert_eq!(press(&mut k, "b"), text("B"));
            k.button("face_north");
            assert!(!k.shift && !k.caps);
            /* A sign does not use the capital up. */
            k.button("face_north");
            assert_eq!(press(&mut k, "."), text("."));
            assert_eq!(press(&mut k, "c"), text("C"));
        }
    }

    #[test]
    fn every_key_is_reached_and_none_is_empty() {
        for kind in KINDS {
            for layout in ["qwerty", "azerty", "qwertz"] {
                for page in 0..3 {
                    let mut k = Keyboard::new(kind, layout);
                    k.page = page;
                    let rows = k.rows();
                    for (r, row) in rows.iter().enumerate() {
                        assert!(!row.is_empty() && row.len() <= 10);
                        k.index = r as i32 * 10;
                        for _ in 0..row.len() {
                            k.button("menu_right");
                        }
                        assert_eq!(k.index, r as i32 * 10, "right goes round");
                    }
                    for _ in 0..4 {
                        k.button("menu_down");
                    }
                    assert_eq!(k.index / 10, 3);
                    assert!(k.labels("Fine").iter().flatten().all(|l| !l.is_empty() && !l.contains('\u{1}')));
                    if kind.letters() && page == 0 {
                        let mut all: Vec<char> = rows.iter().flatten().filter(|x| x.len() == 1).flat_map(|x| x.chars())
                            .filter(char::is_ascii_lowercase).collect();
                        all.sort();
                        assert_eq!(all.iter().collect::<String>(), "abcdefghijklmnopqrstuvwxyz", "{layout}");
                    }
                }
            }
        }
    }

    #[test]
    fn every_ascii_sign_can_be_typed() {
        for kind in [Kind::Text, Kind::Terminal] {
            let mut keys = String::new();
            for page in 0..3 {
                let mut k = Keyboard::new(kind, "qwerty");
                k.page = page;
                keys.extend(k.rows().iter().flatten().filter(|x| x.chars().count() == 1).copied());
            }
            for c in ('!'..='~').filter(|c| !c.is_ascii_uppercase()) {
                assert!(keys.contains(c), "{c} missing for {kind:?}");
            }
        }
    }

    #[test]
    fn the_terminal_keys() {
        let mut k = Keyboard::new(Kind::Terminal, "qwerty");
        press(&mut k, CTRL);
        assert_eq!(k.labels("")[3][3], "CTRL");
        assert_eq!(press(&mut k, "c"), text("\u{3}"));
        assert_eq!(press(&mut k, "c"), text("c"));
        assert_eq!(press(&mut k, ENTER), text("\r"));
        press(&mut k, NUMBERS);
        assert_eq!((k.page, k.index), (1, 0));
        assert_eq!(press(&mut k, ESC), text("\u{1b}"));
        assert_eq!(press(&mut k, TAB), text("\t"));
        press(&mut k, LETTERS);
        assert_eq!(k.page, 0);
    }
}
