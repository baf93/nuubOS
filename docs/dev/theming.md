# Theming (EPIC-008): target design

Agreed with the user 2026-12-22. This is the FINAL target (end of nightly 5). The split between nightly 4 and 5 is at the end. Existing Moods: `docs/themes.md` (format 1, `theme.conf`) and ui.md "Themes".

## Goals (user)
- Easy customisation is one of nuubOS's killer features: users build their own theme in the web interface.
- Extreme customisation around a few key concepts (user 2026-12-22): a handful of ideas a person learns once (moods, components with variants and states, screens as layouts of elements, anchors in u/%) and then combines freely; no special cases per screen.
- As customisable as possible, yet simple. It is built on standard components that the theme customises: flexible, malleable, simple.
- As light and responsive as today. No interpreter on installed themes: a theme is "compiled" when it is installed. Live editing may use a cheap live path.
- Today's look becomes the default theme, pixel-identical. More built-in themes come later; "comics" is the one the user wants.
- Free sharing, with no cost for us or for users.

## Fundamental requirements (user 2026-12-22)
1. **Per user**: the applied theme (and Mood) belongs to each user. The user selection screen (and the OOB/login) uses the theme of the last selected user.
2. **Editor resolution**: the web theme builder shows the user's own console resolution by default. The other resolutions are side previews.
3. **Live view**: a mode in which every edit is shown in real time on the console while the user edits.
4. **Save or export**: a theme can be saved for oneself only (installed on the console, selected for this user), or exported from the web interface as a `.nuubtheme` download to share it.
5. **Versioned**: every theme has a version, and the editor bumps it on each save/export. The console keeps the installed version and shows updates. A theme with the same id and a newer version replaces the old one; older versions are refused unless forced.
6. **Own themes besides the store**: install a `.nuubtheme` from the web interface (upload), or drop the file into a fixed folder that the store app reads (`/userdata/themes/inbox/`, visible as `themes/` on the SMB/web Files share). The store app lists those files next to the catalogue and installs them with the same compiler/validator.
7. **Human-readable theme file** (user 2026-12-22): `theme.json` must stay simple, clear and understandable by a person reading it: plain names (no codes or ids where a word works), only what differs from the base (`extends`), sensible defaults so a small theme is a few lines, units a person can reason about (u, %), comments in the docs with a complete small example. The compiled files are for the engine; the source is for people.
8. **A real theme builder in the web interface** (user 2026-12-22): simple at first glance yet advanced: drag & drop of components, resize handles, snapping, live previews at every resolution, the live view on the console, undo, layers/z-order, property panel. Not a form of fields.

## Principle: a theme is data, never code
All components exist compiled inside nuubUI (Slint). A theme picks variants, sets parameters and places elements. No scripting, so a theme cannot crash the UI or make it slow beyond the validator's budget. Format 1 Moods keep working: they are read as a colour variant of the default theme.

## What a theme can change (four layers)
1. **Base**:
   - colours: the full token set, not only today's 15. Moods = colour variants of a theme; each theme ships one or more;
   - fonts (TTF/OTF in the package) and the text scale;
   - shape: corner radii, borders, shadows, blur;
   - spacing;
   - motion: durations, easing, transition type;
   - sounds: navigation, confirm, back, error, notification;
   - music: background music, per section and per system.
2. **Components**: each standard component has variants plus parameters.
   - Components: game card, system logo, list row, background (solid, gradient, image, per system / section), top bar, Quick Menu, popups, toasts, on-screen keyboard, boot splash, icons.
   - Every component has states: normal, focused, disabled, selected. Each state sets its own parameters (scale, offset, opacity, colour, frame image). The engine animates between states.
3. **Layouts**: per screen. The screens are Home, system list, game list/grid, Game Details, Start Game, Quick Menu.
   - **Presets made by us, as starting points**: carousel, grid, vertical list, shelf, showcase (one big art + list), full-screen art, wheel. Each preset has its own parameters (rows, columns, item size, spacing, focus position, wrap...).
   - **Free layout**: the theme places native elements on the screen.
     - It sets anchors, size (relative to the screen or the parent), z-order, rotation and visibility per state/condition: system, has art, battery low, resolution class.
     - Elements: image, text bound to data (game name, system, year, players, play time, clock, battery, Wi-Fi), the native lists/grids/carousels with an **item template** (also free: a small tree of elements inside the item), decorations, video snap.
     - Per resolution class overrides: 4:3, 1:1, 3:2, 16:9.
   - The presets themselves are written in the free-layout format. A user can start from "grid", open it, move the title and add a sticker. Same data, no wall between "simple" and "advanced".
   - Settings pages and system lists get style only (base + components), not free layout. This keeps every function reachable and the 29 languages fitting. The validator would not otherwise be able to prove that a Settings page still works.
   - Extended (user 2026-12-22: "customizzazione massima e semplice", menu rows, top bar elements, arrangement):
     - top bar: three zones (`left`, `center`, `right`), each an ordered list of the native items (`user`, `clock`, `controllers`, `audio`, `wifi`, `battery`, `battery_percent`); an item left out is not shown, none is essential (user 2026-12-22: the zones may all be empty); the validator checks they fit;
     - menu rows (`list_row`): shape, height, fill, dividers, focus colour and style, icon side; every row stays reachable;
     - Settings arrangement: presets (rail left / right / top, full screen), not free placement.
     - Home essentials (user 2026-12-22): only Systems and Applications must stay reachable; Recently Played is optional; Applications may move into a submenu (one "Applications" tile among the systems that opens their list). The validator refuses a Home without systems or without a way to the applications.
     - Bottom bar (hints) like the top bar: zones with the hint items in the theme's order, none essential (Menu stays on its button even when its hint is hidden).
     - Notifications (toasts) and the login screen (user picker) are styled too: components `toast` (shape, fill, icon, position: top/bottom, left/centre/right) and `user_picker` (layout preset: row, grid, list; avatar shape and size; background as Home's).
     - Home's inner pages are themed like Home (user 2026-12-22): a system's or collection's games (`game_list`), Game Details, Start Game, the applications page, Find results: style through the components, layout through presets + free layout as the screens above.
     - Boot screen (user 2026-12-22: "sarebbe figo, più complesso"): later. The boot picture is drawn three times pixel-identical (kernel splash, labwc's first frame, nuubUI, splash.rs), today recoloured with the Mood (`splash-palette`); a theme logo/picture there needs the kernel and labwc stages to read it at boot (before any user is known: the last user's theme).
     - Settings and Quick Menu style (user 2026-12-22: "lo stile dei bottoni, delle frecce, del testo, e cosi via"): components `button` (shape, fill, border, text weight, focus), `chevron` (the arrow of rows that open a page or a choice: arrow, triangle, plus, none; colour), `toggle`, `slider`, `section_title` (size, weight, case, colour, rule), `row_text` (title/detail sizes and weights), `sheet`/`popup` (corners, fill, scrim), the Quick Menu panel and its tiles (shape, fill, icon style). The same components in the Quick Menu (separate process: it reads the compiled components.conf like the tokens).
4. **Game look**: bezels and shaders.
   - A theme MAY include bezels per system plus a default shader.
   - The same bezels/shaders also exist as separate packs, installed and chosen on their own (user 2026-12-22: both).
   - Priority: game setting > system setting > separate pack chosen by the user > theme > nuubOS default.

## Resolutions: one theme for every screen (user question 2026-12-22)
Screens: 640x480 (4:3), 720x480 (3:2), 720x720 (1:1), HDMI (16:9, UI 1280x720), plus the 480i/576i TV modes. A theme author must not draw 4 versions.
- **Units, not pixels**: sizes in `u` (screen height / 480, the unit the UI already uses), positions as anchors plus percentages. A layout made at one resolution works at the others.
- **Self-adapting presets**: a grid takes a minimum item size and computes the columns itself; a carousel takes the number of visible items; lists take the row height in `u`.
- **Overrides only where needed**: per aspect class (4:3, 3:2, 1:1, 16:9) a theme may override single values ("on 1:1 the title goes under the art"). Anything not overridden comes from the general layout.
- **One image, the compiler adapts it**: backgrounds and art are given once, large, with a focal point and a fit (cover / contain / tile / 9-slice). `themectl build` crops and scales it per resolution around the focal point. Frames and card borders are 9-slice: corners stay sharp, edges stretch.
- **The editor and the validator show all 4 at once**: side-by-side previews. Errors are named: element off screen, overlap with the focused item, text below the minimum size, contrast.

## Bezels and shaders made simple
The hard part of classic bezels (one PNG per resolution with a hole for the game) does not exist here. emud/RetroArch already compute where the picture goes on every screen and for every game (integer, aspect, overscan, Picture Position). The bezel only fills the gaps, never covers the game, and is drawn once per session on the CPU (patch 0010, no per-frame GPU cost).
- **Bezel = parts, not one image**. Per system (or default for all):
  - **matte**: colour, gradient or tiled texture for the gap area;
  - **frame**: a 9-slice image around the picture, so it fits any picture size;
  - **decorations anchored to the gaps** (left panel, right panel, top/bottom strip): logo, console art, text. Each has a "show only if the gap is at least N u" rule plus an alternative for when it does not fit, the way the logo turns vertical today.
  - Today's nuubOS bezel = the default bezel written in this format.
- **Full-image bezel (optional, for artists)**: one image per aspect class with a transparent hole. The validator checks the hole against the real picture rectangle of the system at that resolution and refuses it if the game would be covered. Where no image exists for an aspect class, the parts bezel is used.
- **Shaders**: a theme picks from our list of shaders that are measured on the H700 (CRT, LCD grid, LCD3x, sharp, dot matrix…) and sets their parameters (strength, mask, curvature), per system. Shaders work in game pixels, so resolution does not matter. Custom shader files exist only in separate packs, with a "may be slow" warning, never inside a shared theme.

## Compilation on install (`nuubos-themectl build`)
The heavy work happens once, at install or when a theme is saved from the editor:
- resolve `extends` (a theme stores only what differs from its base);
- validate the schema;
- check readability: contrast, text at Extra Large, every element on screen at the 4 resolutions (640x480, 720x480, 720x720, HDMI 1280x720 UI);
- check the asset budget;
- resolve the free layout into absolute rectangles per resolution class. At runtime the UI draws a flat list of known element kinds at known positions. No layout solving per frame.
- pre-scale images for each resolution, pack the icons into an atlas, subset fonts to the glyphs of the 29 languages, convert sounds to the mixer's format;
- write one compact compiled file (`/userdata/themes/<id>/compiled/`) that nuubUI reads at start like today's tokens;
- on any failure the previous compiled theme stays. A theme that fails at start falls back to the default; safe mode always uses the default.

Performance budget (measured on the H700, default theme = today's numbers): Home scroll frame time, startup time, RAM, compiled theme size. The validator refuses themes above the budget and says why.

Slint feasibility to check first:
- a `for` repeater over a flat element model with an `if` per kind (only the matching child is instantiated);
- item templates inside native lists;
- state transitions as `animate` on bound properties.

## Web editor (in the console's web interface)
- **Quick**: pick a starting theme, the main colour, the background and the font. A theme in 2 minutes.
- **Components**: per component, pick a variant and tune parameters with sliders, colour pickers and asset upload.
- **Layout**: pick a preset per screen, then "customise" turns it into a free layout. Drag elements, snap to the grid, see the bounds at all 4 resolutions.
- **Two ways to build a layout (user 2026-12-22)**:
  - **Simple**: start from an existing layout and change its properties.
  - **Advanced**: start from an empty screen, drag standard components from a palette (game list/grid/carousel, image, text bound to data, clock, battery, logo, decoration...) and set each one's properties in a side panel.
  - Both edit the same data: a preset opened in the advanced view is just its components, already placed.
  - The validator requires the essentials of each screen (on Home: one navigable list of systems/games), so an empty or unusable screen cannot be saved.
- **Code**: the theme.json, for power users.
- **Live**: every change is applied on the console at once over the existing web connection (no restart). The editor can drive the console to each screen. Preview in the browser too: Slint compiles to WebAssembly, so the browser could show the same UI at the 4 resolutions with no cost for the console. Verify the size and that the same .slint builds for wasm.
- Readability and budget warnings appear while editing, not only on save.
- Undo, reset per component, export as a `.nuubtheme` file (a zip: theme.json + assets + preview).

## Sharing (user 2026-12-22)
- A theme is one `.nuubtheme` file: anyone can pass it around.
- **Submit**: a nuubOS Discord channel (#themes). Users post the file there.
- **Publish**: we validate (themectl build + licence + no protected logos/trademarks in public themes) and upload to SourceForge (theme files + a signed `catalog.json` with name, author, licence, version, min nuubOS, previews). The GitHub Releases mirror works like the OTA hosts.
- **Install**:
  - from the console: Settings › Theme › Get Themes (browse previews, install with one press);
  - from the web interface (gallery + upload of a file);
  - by copying to `themes/` on the SD.
- Previews are made by ui-shot at the 4 resolutions during our validation, never taken on trust from the submitter.
- Cost: zero (SourceForge + Discord).

## Format and compatibility
- `theme.json` with `format` (2 = this design; 1 = Moods, still read).
- Freeze rule: format v1 of this design (`format: 2`) is frozen at 1.1.0-rc.1. Every shared theme must keep working in every later version. New fields are optional, and unknown fields are ignored with a warning.


## theme.json schema (draft 2026-12-22, format 2 "preview" until 1.1.0-rc.1)
```
{
  "format": 2,
  "id": "comics", "name": "Comics", "author": "...", "version": "1.0", "license": "CC-BY-4.0",
  "min_nuubos": "1.1", "extends": "nuubos",          // base theme: only what differs is stored
  "description": "...", "preview": "preview.png",
  "moods": {                                         // colour variants; the first is the default
    "classic": { "name": "Classic", "colors": { "accent": "#3a86ff", "background": "#0d0e10", ... } }
  },
  "fonts":  { "ui": "fonts/Bangers.ttf", "title": "fonts/Bangers.ttf", "scale": 1.0 },
  "shape":  { "radius_s": 4, "radius_m": 8, "radius_l": 16, "border": 1, "shadow": "soft" },
  "space":  { "xs": 4, "s": 8, "m": 12, "l": 20 },
  "motion": { "focus_ms": 180, "page_ms": 200, "easing": "ease-out", "page": "slide" },
  "sounds": { "navigation": "sfx/move.wav", "select": "...", "back": "...", "error": "...", "launch": "...", "quick-settings": "...", "screenshot": "..." },
  "music":  { "home": "music/home.mp3", "systems": { "snes": "music/snes.mp3" }, "volume": 0.4 },
  "components": {                                    // per component: variant + parameters + states
    "game_card": { "variant": "cover", "radius": "radius_m", "frame": "img/card.9.png",
                   "states": { "focused": { "scale": 1.1, "border": "accent", "border_w": 3 } } },
    "list_row":  { "variant": "pill", ... }, "background": { "variant": "gradient", ... }, ...
  },
  "screens": {                                       // layouts
    "home":      { "preset": "carousel", "params": { "item": [140, 190], "gap": 22 } },
    "game_list": { "elements": [ ... ] }             // free layout = what a preset expands to
  },
  "games": {                                         // bezels/shaders
    "default": { "bezel": { "matte": {...}, "frame": {...}, "decor": [...] }, "shader": { "id": "crt", "strength": 0.3 } },
    "systems": { "gb": { "bezel": {...} } }
  },
  "overrides": { "1:1": { "<element id>": { ... } }, "4:3": {...}, "3:2": {...}, "16:9": {...} }
}
```
- Values may name tokens ("accent", "radius_m") instead of literals; the compiler resolves them, so a Mood switch only changes colours.
- Units: numbers = u (logical height / 480), "N%" = of the parent; colours `#RRGGBB(AA)`.
- Element (free layout): `id`, `kind` (rect, image, text, list, clock, battery, wifi, logo, ...), `anchor`, `pivot`, `pos`, `size`, `rot`, `z` (array order), `visible_when` (state/system/battery_low/has_art), `bind`, style fields, `states`; a list has `layout` (carousel/grid/list/wheel/shelf), its params and `template` (elements relative to the item).
- What the editor offers is only what the engine can draw cheaply (user 2026-12-22: we decide what is possible). The compiler rewrites costly forms: opacity becomes an overlay or a baked image, rounded covers are pre-rounded. Anything it cannot rewrite is not offered.
- Today's home.slint: 30 distinct literal colours (90 uses) besides 566 Theme token uses, font sizes as expressions of `u`/`s`, durations 120-700 ms: all become tokens of the default theme.

## Release (user 2026-12-22)
Everything above ships in nightly 4 (no nightly 5): a big nightly, then RCs to fix bugs and optimise. The format is a "preview" until 1.1.0-rc.1, then frozen. Work order:
1. Feasibility on the H700 (PoC, scratchpad `themepoc`: flat element model + item templates; frame times on the CubeXX; long lists).
2. Full theme.json schema (all four layers) + `themectl build` compiler/validator.
3. Default theme = today's look, pixel-identical (ui-shot diff at the 4 resolutions), screen by screen; base tokens, components and states.
4. Layout presets + free layout on Home, system list, game list, Game Details, Start Game, Quick Menu.
5. Bezels/shaders in the theme and as packs.
6. Web editor (simple/advanced, live on the console, preview).
7. Sharing: .nuubtheme export, Discord submissions, SourceForge catalogue, Get Themes on the console and the web.
8. The comics theme.

## Implementation status
- Step 2 DONE (2026-12-22): `nuubos-theme-build` (Rust, `nuubos-themes/src/compiler`, serde_json + image as nuubos-remote vendors them; a cargo-package for the target and a host-cargo-package that compiles the built-ins at image build, `--strip $(TARGET_DIR)`). Reads theme.json format 2 and theme.conf format 1 (a Mood = one mood extending `nuubos`). Resolves `extends` (at most 4, cycles refused; a base's assets keep the base's folder), moods (each mood's colours on top of the base's first mood; a colour may name another token), shape/fonts/motion/sounds/music, components (variants, states, params), screens (preset + params, or free-layout elements resolved per class 4:3 640x480, 3:2 720x480, 1:1 640x640, 16:9 1280x720, u = h/480, anchors/pivot/%, class overrides by element id, list templates inside the item), games (bezel parts, 9-slice frame, decor, full images per class, shaders sharp/smooth/pixel/grid/crt). Refuses: contrast (format 2 only: text >= 7 on background/surface, >= 4.5 secondary on surface / text and accent-text on focus-fill, accent >= 3 on background; format 1 warns), off-screen elements (`bleed` allows), text < 11 px, a screen without its list (home/system_list/game_list), quick_menu with free layout, paths outside the theme, links, missing files, images > 4096 a side, fonts > 8 MiB, sounds > 1 MiB, music > 16 MiB, package > 64 MiB, min_nuubos above 1.1. Warns: unknown fields (ignored, forward compatible), state opacity (drawn as an overlay). Output `<theme>/compiled/`: manifest.conf, tokens.conf (default mood) + tokens-<mood>.conf (format 1 key=value lines, so every old reader keeps working), components.conf, screens.conf, games.conf, layout-<class>.tsv (`E` element rows with rects, `P` property rows). A failed build keeps the previous compiled folder. Host test `nuubos-themes/tests/compiler.py`.
- `nuubos-themectl`: list/selection read compiled manifests only (0.05 s for 12); `install [--force]` (folder, .tar, .nuubtheme zip; id checked against built-ins before compiling; an older version refused, requirement 5; themes extending it are recompiled), `inbox` (themes/inbox/*.nuubtheme, requirement 6), `select USER ID [MOOD]` (MOOD= next to THEME=), `selected` adds mood/tokens/name, `moods ID`, `remove` refused while another theme extends it; Moods installed by 1.0 are compiled on first use. Built-in `nuubos` is `theme.json` now (theme.conf gone). Readers moved to the compiled tokens: nuubUI `themes.rs` (`tokens=`), Quick Menu `read_theme_tokens`, lightingd (MOOD, compiled, then theme.conf). Host test `tests/themes.sh` (passes the compiler binary). Deployed on the CubeXX: list, selection, live Mood switch and splash palette as before.
- Step 3, first part (2026-12-22): new colour tokens (format 2; a format 1 Mood takes them from the default theme) `success` #43d17a and `danger` #ff5c5c (battery), `notice` #ffc94a (gold notices/captions), `dimmed` #6f757e (ink of dimmed items), `avatar-fill` #11151a (behind avatars and app icons); `Shape` (radius tokens) is settable (`shape.radius-xs..xl`); `Motion.factor` = 1 / `motion.speed` multiplies every `animate` duration of home.slint, files_app, media_app (not the marquee's scroll speed); `font.scale` multiplies the device Text Size (`apply_text_size` x `themes::font_scale()`). themes.rs applies every token and resets missing ones to the built-in values. Literals left on purpose (design, not Mood): greys and veils over cover art and avatars, transparent and white. Proof: ui-shot all scenes (1420 PNGs, en, every resolution) byte-identical before/after. Not yet applied by the UI: fonts.ui/title (Slint registers fonts at build time: runtime loading to solve), motion.page/easing, sounds, music, components, screens, games (compiled and validated, engine in step 4/5).
- Fonts, sounds, music (2026-12-22): `fonts.ui` is registered at run time through Slint's `unstable-fontique-011` API (`shared_collection().register_fonts`, once per file) and becomes the window's `default-font-family` (`theme-font-family`, "Cantarell" without one); glyphs it lacks fall back like Cantarell's (Noto). `fonts.title` is compiled but not drawn yet (step 4). Sounds are audiod's cues (navigation, select, back, error, launch, quick-settings, screenshot; boot/restart/poweroff stay nuubOS's: they play with nobody signed in), 16 bit PCM WAV only (audiod's player; the compiler checks the header); music MP3 only. `nuubos-themectl assets [USER]` links them in `/run/nuubos/theme/{sounds/<cue>.wav,music/home.mp3}` (replaced as a whole; nuubUI runs it whenever it applies a user's theme, "none" = nuubOS's in safe mode); audiod plays a theme cue when its link exists, Home music = the user's own MP3s, else the theme's, else the bundled selection. Per-system music, motion.page/easing, components, screens, games: compiled, engine in step 4/5.
- Verified on the CubeXX (2026-12-22, QA profile, test theme with DejaVu Sans Bold, a green mood, corners 2, a navigation cue): font, colours and the cue link applied live through `select`; restored. Found: a wider font cuts fixed-width labels (the bottom hint bar's "Menu" at 720x720). Fixed: the compiler measures the width of a sample line ("The quick brown fox... 0123456789", skrifa, in em) against Cantarell Regular (25.5662 em) and lowers `font.scale` so text never runs wider than today's, with a warning (DejaVu Sans Bold 32.647 em -> 0.783); a font needing less than 0.75 is refused.
- Deploy gotcha: `S50nuubos-ui restart` does not restart nuubui-home; use `stop`, `killall labwc`, `start` (build-deploy.md). A compiler change needs `host-nuubos-themes-rebuild` too (the image's built-ins are compiled by the host binary).
- Step 4, Home slice (2026-12-22): nuubUI reads `layout-<class>.tsv` (class from the window's aspect, relaid out when the window size changes) and draws the Home's top-level elements: `rect` (fill, radius), `image`, `text` (text or bind `user.name`, font_size, colour), `clock`. Elements before the `list` in the array are drawn behind the Home, after it in front (z = array order). A `list` bound to `rows` moves and sizes the native Home rows (`theme-rows-*`), so a theme can confine today's rows to any region. Without a layout file nothing changes (ui-shot 1420/1420 identical). Verified on the CubeXX at 720x720 (side panel with clock and user name, rows in the right 70 %, accent stripe in front).
- Step 4, components (2026-12-22). What nuubUI draws, in plain words in theme.json (anything else is validated and warns "drawn as nuubOS's for now"):
  - `game_card`: `radius` = a corner name or 0..48 px (covers are pre-rounded by the Rust loaders with the same value: `themes::cover_radius`, part of the cover cache key, so a theme switch reshapes them; before, Rust used a fixed 12 even when a theme changed `corners.medium`).
  - `focus` (one look for every focus ring of the UI, a key concept rather than a per-card setting): `variant` ring (glow + ring + dark gap, today) or border (the band alone on the edge), `color` (token or hex, default accent-light), `width` 1..8. Refused below contrast 3 against the background: the focus must always be seen.
  - `background`: solid (the window clear), gradient (`from`, `to`, `angle` CSS degrees; text contrast checked on both ends), image (`image`, `focus` [x %, y %] kept in view, `dim` 0..0.9). The compiler crops, scales and darkens the picture once per class at the largest physical size (4x3 640x480, 3x2 720x480, 1x1 720x720, 16x9 1920x1080, JPEG q88 in compiled/) and refuses it when text on its average colour is below 4.5 ("raise dim"). Install of a 1600x1000 picture: 4.9 s on the CubeXX.
  - `top_bar`: default or minimal (no fill, no rule: the background shows). Costs nothing.
  - Cost, CubeXX 720x720, GPU fragment time of nuubui-home for one Home move (fdinfo `drm-engine-fragment` per DRM client, profiling on; `tools/uinput-nav` posts a controller toast, same in every run): nuubos 149; picture as a Slint Image 265, gradient as a Slint Rectangle 291: FemtoVG shades every pixel of a fill with its general shader and blends it (~5-6 ms per animated frame, HDMI would drop below 60 fps). Fix: `underlay.rs` draws the background with raw OpenGL in Slint's BeforeRendering notifier (right after the window clear; FemtoVG resets its whole GL state at each render): one opaque quad, one texture fetch; the gradient's colour computed per vertex (exact for a linear gradient). Result: picture 145-163, gradient 158-177 (first per-pixel version 177-190). Idle Home draws nothing either way. Slint takes one rendering notifier per window: the boot frame pacing hook runs from the underlay's (AfterRendering). The Slint Image/Rectangle stay as the fallback (software renderer, ui-shot). Home's edge fades use Theme.background and show as darker bands on a picture (open point).
- Step 4, bars and Home rows (2026-12-22):
  - `top_bar` / `bottom_bar`: `left`, `center`, `right` = ordered lists of the bar's native items (top: user, clock, controllers, audio, wifi, battery, battery_percent; bottom: confirm, details, back, find, settings, menu); `top_bar.zones=1` is written even when every zone is empty. The bottom zones apply on Home, a system's games and the applications page; Settings/Find/sheets keep their hints. Without zones the hand-placed bars of nuubOS are drawn (pixel-identical).
  - `screens.home.rows`: the sections Home shows, in order (recent, systems, collections, apps); systems is required (`ERR essential`). Without `apps` the applications become one "Applications" tile at the end of Systems that opens a page with their row alone (Back returns to the tile). Home starts on the theme's first row. Slint sums the row heights in the order of the old fixed layout, so the default stays pixel-identical (another summation order moved 68 pixels at 720x720).
  - ui-shot scenes `theme_look`, `theme_rows`, `theme_apps_page`. CubeXX: zones, rows [systems, recent], tile, page and Back checked (2026-12-22).
- Step 4, Settings style (2026-12-22): `list_row` (variant card = nuubOS, flat = no face until focused, pill; `radius`; `fill` checked against text, `focus_fill` against accent-text), `chevron` (arrow, triangle, plus, none; `color`), `section_title` (`size` 11..20, `weight`, `uppercase`, `color`), `button` (`radius`, `fill`, `focus_fill`). Rows' focus outline follows `focus.color`. ui-shot `theme_settings`; CubeXX checked (pill rows, triangles, upper-case titles).
- Step 4, Quick Menu and notifications (2026-12-22): the Quick Menu reads the selected theme's `compiled/components.conf` next to its tokens (`read_theme_tokens`, `apply_look!` on the menu and the notification window; its own `Look` global in quick_menu.slint, exported to ui-shot as `QmLook`). Shared with Settings: `list_row` (QmRow, QmSliderRow), `section_title`, `focus.color`. Its own: `quick_menu` (`radius` of the free edge, `fill` for panel, header and footer; text contrast >= 4.5; variant sheet drawn as panel for now), `toast` (variant card/pill, `radius`, `fill` text contrast >= 4.5, `icon` round/square/none, `position` top_right/top_left/top_center: the notification surface is anchored when it is mapped, the copy over the full-screen menu follows). Not yet: toggles/sliders, Power OSD, volume OSD, popups. ui-shot `theme_qm`, `theme_qm_flat`; CubeXX: toast pill at the top centre with the square icon (the virtual pad's Mode key does not open the Quick Menu: check the menu itself by hand or in ui-shot).
- Step 4, login, toggles, sliders, popups (2026-12-22): `user_picker` (variant carousel = nuubOS, list, grid: up/down move by a row, `user-picker-columns`; `avatar` rounded/circle/square; `radius`; `fill`/`focus_fill` text contrast >= 4.5; the picker draws the theme's background itself, gradient or picture: with the OpenGL underlay themes.rs keeps a Slint copy of the picture too, it covers Home). The picker wears the last user's theme. `toggle` (switch, square; `color` >= 3 on the background), `slider` (line, thin; `color`), `popup` (`radius`, `fill`; Home's dialogs and choice sheet, the Quick Menu's dropdowns and volume OSD; variant sheet drawn as card). Home and Quick Menu read the same keys. ui-shot `theme_login_list`, `theme_login_grid`, `theme_controls`, `theme_qm_controls`. CubeXX: grid login with round avatars over a gradient (open it with `nuubos-usersctl request-switch`, close with `cancel-switch`). The software renderer (ui-shot) does not clip images to rounded corners: avatar shapes show only on the device.
- Step 4, inner pages (2026-12-22): every component above (cards, focus, rows, buttons, chips via tokens, bars, background, popups) already styles a system's games, Game Details, Start Game and Find. On top, `screens.<page>.params` without a preset or elements: `game_list` `columns` 2..6 (else by width) and `info` (false = no panel under the focused cover; the list view keeps its side panel), `game_details` `cover` left/right. Other params without a preset warn. Free layouts of the inner pages stay for later (the Home slice draws only Home). ui-shot `theme_pages_grid`, `theme_pages_details`.
- Step 8, first themes (2026-12-22, nightly 4 = Christmas Eve): built-in `jingle` ("Jingle"; it was the catalogue's first theme until the user moved the store's publishing to the RCs, 2026-12-22 late: snowy winter night, moods Snow red / Evergreen green, gold focus ring, pill rows, minimal top bar, round avatars) and `kapow` ("Kapow!": comic-book page, moods Kapow yellow / Pop pink, Comic Neue Bold as the UI font (SIL OFL 1.1, `fonts/OFL.txt`), square corners, border focus, square toggles, login grid). Backgrounds are drawn from code by `tools/theme-art/make.py` (SVG rasterised by ImageMagick, 1920x1080 JPEG), no outside artwork. `nuubos-theme-build` writes `compiled/` into the folder it builds: ignored in git for the source themes.
- Step 7, theme store, reduced (2026-12-22; code in nightly 4, the catalogue is published in the RCs, user 2026-12-22 late: until then the dropdown shows nothing more): the catalogue is `catalog` + `catalog.sig` (Ed25519, the OTA release key; raw 64 bytes like manifest.sig): `format=1`, `theme=<id>\t<version>\t<name>\t<author>\t<min nuubOS>\t<bytes>\t<sha256>\t<file>`, `end=1`, next to the `<id>-<version>.nuubtheme` zips. Hosts: SourceForge `files/themes/`, then the GitHub release `themes`. Publishing: `tools/themes/make-catalog.py OUT` packs `nuubos-themes/store/*` (compiler `--check` first, compiled/ left out), writes and signs the catalogue (asks the release passphrase); upload OUT to both hosts. Console: `nuubos-themestore list` (fetch + verify; offline the last verified copy in /userdata/.nuubos-themes) and `get ID` (size + SHA-256 against the verified catalogue, then `nuubos-themectl install --force`). UI: Settings → General → Theme opens at once with the installed themes; the catalogue's themes not installed are appended when it arrives ("Name • Author • Download", value `store:<id>`, no preview); confirming one keeps the dropdown open with "Downloading…" (string 1600), then installs, selects and applies it, or says "Not available right now" (1601). Host test `nuubos-themes/tests/store.sh COMPILER` (test key, local HTTP server, fake themectl; refuses a changed package and a changed catalogue). Not yet: previews, web gallery, community submissions, updates of installed catalogue themes.
- Next in step 4: visible_when, list templates and card variants, the presets written as free layout, the other screens (system list, game list, Game Details, Start Game), fonts.title, motion.page/easing, per-system music, components engine.

## Feasibility PoC (2026-12-22)
Prototype in the session scratchpad (`themepoc`: `ui/poc.slint`, `src/main.rs`, four themes carousel/grid/comics/showcase). A theme JSON (anchors, pivot, pos/size in u or %, per-aspect-class overrides by element id) is compiled in Rust into a flat `[El]` model plus a list item template `[TEl]` with a normal and a focused state. Slint draws it with `for` + `if kind == …`; `transform-rotation` works on any element; state changes animate. Host: built with the ui-shot docker recipe, target dir `.cache/nuubos/themepoc-target*` (the scratchpad tmpfs fills up). Device build: host cargo `--target aarch64-unknown-linux-gnu`, linker `aarch64-buildroot-linux-gnu-gcc`, the sysroot's pkg-config; run as a second Wayland client with `SLINT_FULLSCREEN=1 SLINT_BACKEND=winit-femtovg`.
- Compile time: 0.05-0.2 ms per resolution (host and CubeXX). The compiled form costs nothing at start.
- CubeXX, focus moving every 120 ms (continuous animation), UI-thread render time per frame p50/p95: grid 5.7/9.6 ms, comics (rotated cards, thick borders) 5.5/8.1, showcase 3.3/18, carousel 25.8/32.8 (!).
- The carousel's cost was `opacity: 0.75` on covers clipped with a corner radius: each becomes an offscreen layer. With the opacity removed: 7.2/10.1 ms; radius removed but opacity kept: 13.4/15.6 ms. Rule for the compiler: never emit opacity < 1 on images or groups. Turn it into an overlay rect of the background colour (same look on an opaque background) or bake it into a pre-processed image. Rounded covers come pre-rounded (as library.rs already does), never as clip + radius. The validator measures/estimates the cost and refuses what it cannot rewrite.
- Still to solve in the real engine: list virtualisation (Rust feeds only the visible window of items, as Home does today; the PoC instantiates all 40 items); one template per list (the PoC has one per screen); the list clip must leave room for the focused item's scale (the PoC cuts the zoomed card).
