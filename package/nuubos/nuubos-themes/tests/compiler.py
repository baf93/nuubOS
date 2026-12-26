#!/usr/bin/env python3
# Host test: nuubos-theme-build (format 2 compiler/validator, docs/dev/theming.md).
# Run: python3 package/nuubos/nuubos-themes/tests/compiler.py BUILD_BINARY
import json, os, shutil, struct, subprocess, sys, tempfile, zlib

here = os.path.dirname(os.path.abspath(__file__))
builtins = os.path.join(here, '..', 'src', 'themes')
# The compiler of the last build (output/h700/host) when there is one: the
# .cache tools build goes stale between builds.
out = os.path.join(here, '..', '..', '..', '..', 'output', 'h700', 'host', 'bin', 'nuubos-theme-build')
exe = sys.argv[1] if len(sys.argv) > 1 else out if os.access(out, os.X_OK) else os.path.join(here, '..', '..', '..', '..', '.cache', 'nuubos', 'themec-target', 'release', 'nuubos-theme-build')
t = tempfile.mkdtemp()
fails = 0

def check(name, cond, out=''):
    global fails
    if not cond:
        print('[FAIL]', name); fails += 1
        if out: print('   ', out.strip().replace('\n', '\n    '))

def png(path, w, h, rgba=b'\0\0\0\xff'):
    raw = b''.join(b'\0' + rgba * w for _ in range(h))
    def chunk(k, d): return struct.pack('>I', len(d)) + k + d + struct.pack('>I', zlib.crc32(k + d))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))

def wav(path, bits=16):
    data = b'\0\0' * 800
    fmt = struct.pack('<HHIIHH', 1, 1, 16000, 16000 * bits // 8, bits // 8, bits)
    open(path, 'wb').write(b'RIFF' + struct.pack('<I', 4 + 8 + len(fmt) + 8 + len(data)) + b'WAVE'
                           + b'fmt ' + struct.pack('<I', len(fmt)) + fmt + b'data' + struct.pack('<I', len(data)) + data)

# A real font for the width check: the image's DejaVu Sans Bold (28 % wider
# than Cantarell), else the host's.
FONT = next((f for f in [os.path.join(here, '..', '..', '..', '..', 'output', 'h700', 'target', 'usr', 'share', 'fonts', 'dejavu', 'DejaVuSans-Bold.ttf'),
                         '/usr/share/fonts/TTF/DejaVuSans-Bold.ttf', '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'] if os.path.exists(f)), None)
if not FONT:
    print('[SKIP] theme compiler: no DejaVu Sans Bold to test fonts with'); sys.exit(0)

def theme(name, doc, files=()):
    d = os.path.join(t, name)
    os.makedirs(d, exist_ok=True)
    for f in files:
        os.makedirs(os.path.dirname(os.path.join(d, f)) or d, exist_ok=True)
        if f.endswith('.png'): png(os.path.join(d, f), 8, 8)
        elif f.endswith('.wav'): wav(os.path.join(d, f))
        elif f.endswith('.ttf'): shutil.copy(FONT, os.path.join(d, f))
        else: open(os.path.join(d, f), 'wb').write(b'x')
    json.dump(doc, open(os.path.join(d, 'theme.json'), 'w'))
    return d

def build(d, *extra):
    p = subprocess.run([exe, '--themes', builtins, '--themes', t, *extra, d], capture_output=True, text=True)
    return p.returncode, p.stdout

def base(**kw):
    d = {'format': 2, 'id': 'neon', 'name': 'Neon', 'author': 'Someone', 'version': '1.2',
         'min_nuubos': '1.1', 'extends': 'nuubos',
         'moods': {'pink': {'name': 'Pink', 'colors': {'accent': '#ff2fa0', 'accent-light': 'accent'}},
                   'cyan': {'name': 'Cyan', 'colors': {'accent': '#22d3ee'}}}}
    d.update(kw)
    return d

GRID = {'elements': [
    {'id': 'bg', 'kind': 'rect', 'size': ['100%', '100%'], 'fill': 'background'},
    {'id': 'title', 'kind': 'text', 'bind': 'game.name', 'anchor': 'top', 'pos': [0, 12], 'size': ['90%', 30], 'font_size': 22, 'color': 'text'},
    {'id': 'games', 'kind': 'list', 'layout': 'grid', 'bind': 'games', 'anchor': 'bottom', 'pos': [0, -10], 'size': ['96%', 380],
     'params': {'item': [120, 160], 'gap': 12},
     'template': [{'id': 'art', 'kind': 'cover', 'size': ['100%', '100%']},
                  {'id': 'name', 'kind': 'text', 'bind': 'game.name', 'anchor': 'bottom', 'size': ['100%', 20], 'font_size': 13}]},
    {'id': 'sticker', 'kind': 'image', 'image': 'img/star.png', 'anchor': 'top-right', 'pos': [-8, 8], 'size': [40, 40], 'rot': 12}]}

# 1. A complete format 2 theme.
d = theme('neon', base(fonts={'ui': 'fonts/Neon.ttf', 'scale': 1.1}, shape={'corners': {'medium': 6}},
                       motion={'speed': 1.5}, sounds={'navigation': 'sfx/move.wav'}, music={'home': 'music/home.mp3', 'volume': 0.5},
                       components={'game_card': {'variant': 'cover', 'radius': 'medium'},
                                   'focus': {'variant': 'border', 'color': 'accent', 'width': 4},
                                   'background': {'variant': 'gradient', 'from': '#101830', 'to': 'background', 'angle': 180},
                                   'top_bar': {'variant': 'minimal', 'left': ['clock'], 'center': ['user'], 'right': ['wifi', 'battery', 'battery_percent']},
                                   'bottom_bar': {'variant': 'minimal', 'left': ['confirm', 'back'], 'right': ['menu']},
                                   'list_row': {'variant': 'flat', 'radius': 'small', 'focus_fill': '#18283c'},
                                   'chevron': {'variant': 'triangle', 'color': 'accent'},
                                   'section_title': {'size': 12, 'weight': 700, 'uppercase': True},
                                   'button': {'radius': 4, 'focus_fill': 'accent-light'},
                                   'quick_menu': {'radius': 'huge', 'fill': 'surface'},
                                   'toast': {'variant': 'pill', 'icon': 'square', 'position': 'top_left'},
                                   'user_picker': {'variant': 'grid', 'avatar': 'circle', 'radius': 'small'},
                                   'toggle': {'variant': 'square', 'color': 'accent'}, 'slider': {'variant': 'thin'}, 'popup': {'radius': 'tiny', 'fill': 'surface'}},
                       screens={'game_list': GRID, 'home': {'preset': 'carousel', 'params': {'item': [140, 190]}}},
                       overrides={'1:1': {'title': {'pos': [0, 40]}}},
                       games={'default': {'shader': {'id': 'crt', 'strength': 0.3}},
                              'systems': {'gb': {'bezel': {'matte': {'color': '#202020'},
                                                           'frame': {'image': 'img/frame.png', 'slice': [2, 2, 2, 2]},
                                                           'edge': {'top': {'image': 'img/star.png', 'height': 30}},
                                                           'decor': [{'at': 'left', 'logo': True, 'min_gap': 60, 'stand': True}]}}}}),
          ['fonts/Neon.ttf', 'sfx/move.wav', 'music/home.mp3', 'img/star.png', 'img/frame.png'])
rc, out = build(d)
check('format 2 theme compiles', rc == 0 and 'OK neon 1.2' in out, out)
c = os.path.join(d, 'compiled')
tok = dict(l.split('=', 1) for l in open(os.path.join(c, 'tokens-pink.conf')).read().splitlines())
check('mood colour set', tok.get('accent') == '#ff2fa0')
check('token naming a token resolves', tok.get('accent-light') == '#ff2fa0')
check('unset colours come from the base', tok.get('background') == '#0d0e10')
check('second mood keeps the base for the rest', 'accent=#22d3ee' in open(os.path.join(c, 'tokens-cyan.conf')).read())
check('shape overridden, the rest inherited', tok.get('shape.radius-m') == '6' and tok.get('shape.radius-l') == '16')
check('assets relative to the theme', tok.get('font.ui') == 'fonts/Neon.ttf' and tok.get('sound.navigation') == 'sfx/move.wav' and tok.get('music.home') == 'music/home.mp3')
check('motion', tok.get('motion.speed') == '1.5' and tok.get('motion.page') == 'slide')
check('a wider font is scaled to Cantarell\'s width', tok.get('font.scale') == '0.783' and 'wider than nuubOS' in out, tok.get('font.scale', '') + out)
man = open(os.path.join(c, 'manifest.conf')).read()
check('manifest', 'moods=pink,cyan' in man and 'version=1.2' in man and 'extends=nuubos' in man, man)
l43 = open(os.path.join(c, 'layout-4x3.tsv')).read().splitlines()
l11 = open(os.path.join(c, 'layout-1x1.tsv')).read().splitlines()
row = lambda lines, i: next(x.split('\t') for x in lines if x.startswith('E\tgame_list\t' + i + '\t'))
title43, title11 = row(l43, 'title'), row(l11, 'title')
check('anchor t + 90% at 640x480', title43[5:9] == ['32.00', '12.00', '576.00', '30.00'], str(title43))
check('1:1 override and u = h/480', title11[6] == '53.33', str(title11))
check('template laid out in the item', row(l43, 'art')[3] == 'games' and row(l43, 'art')[7:9] == ['120.00', '160.00'])
check('colour token stays a name (each mood has its value)', 'P\tgame_list\tbg\tfill\tbackground' in l43)
check('every class compiled', all(os.path.exists(os.path.join(c, f'layout-{k}.tsv')) for k in ('4x3', '3x2', '1x1', '16x9')))
comp = open(os.path.join(c, 'components.conf')).read().splitlines()
check('card radius resolved from the corner', 'game_card.radius.px=6' in comp, '\n'.join(comp))
check('components kept readable', 'focus.color=accent' in comp and 'background.to=background' in comp and 'top_bar.variant=minimal' in comp, '\n'.join(comp))
check('top bar zones kept in order', 'top_bar.zones=1' in comp and 'top_bar.left.0=clock' in comp and 'top_bar.right.2=battery_percent' in comp, '\n'.join(comp))
check('bottom bar zones', 'bottom_bar.zones=1' in comp and 'bottom_bar.left.1=back' in comp and 'bottom_bar.variant=minimal' in comp, '\n'.join(comp))
check('settings style', 'list_row.radius.px=8' in comp and 'chevron.variant=triangle' in comp and 'section_title.uppercase=true' in comp and 'button.radius.px=4' in comp, '\n'.join(comp))
check('quick menu and notification style', 'quick_menu.radius.px=28' in comp and 'quick_menu.fill=surface' in comp and 'toast.variant=pill' in comp and 'toast.position=top_left' in comp, '\n'.join(comp))
check('login style', 'user_picker.variant=grid' in comp and 'user_picker.avatar=circle' in comp and 'user_picker.radius.px=8' in comp, '\n'.join(comp))
check('toggle and slider', 'toggle.variant=square' in comp and 'toggle.color=accent' in comp and 'slider.variant=thin' in comp and 'popup.radius.px=4' in comp, '\n'.join(comp))
check('screens and games flattened', 'home.preset=carousel' in open(os.path.join(c, 'screens.conf')).read()
      and 'systems.gb.bezel.frame.slice.0=2' in open(os.path.join(c, 'games.conf')).read())

# 1b. A background picture: cropped, darkened and stored per class.
bg = theme('photo', base(id='photo', components={'background': {'variant': 'image', 'image': 'img/bg.png', 'focus': [50, 30], 'dim': 0.5}}))
os.makedirs(os.path.join(bg, 'img'), exist_ok=True)
png(os.path.join(bg, 'img', 'bg.png'), 300, 100, b'\x60\x80\xa0\xff')
rc, out = build(bg)
cb = os.path.join(bg, 'compiled')
check('background picture compiles', rc == 0, out)
check('one picture per class', all(f'background.file.{k}=compiled/background-{k}.jpg' in open(os.path.join(cb, 'components.conf')).read()
                                   and open(os.path.join(cb, f'background-{k}.jpg'), 'rb').read(2) == b'\xff\xd8' for k in ('4x3', '3x2', '1x1', '16x9')))
def jpeg_size(path):
    b = open(path, 'rb').read(); i = 2
    while i < len(b):
        m, n = b[i + 1], struct.unpack('>H', b[i + 2:i + 4])[0]
        if m in (0xc0, 0xc2): return struct.unpack('>HH', b[i + 5:i + 9])[::-1]
        i += 2 + n
check('picture at the class size', jpeg_size(os.path.join(cb, 'background-16x9.jpg')) == (1920, 1080) and jpeg_size(os.path.join(cb, 'background-1x1.jpg')) == (720, 720))
light = theme('light', base(id='light', components={'background': {'variant': 'image', 'image': 'img/bg.png'}}))
os.makedirs(os.path.join(light, 'img'), exist_ok=True)
png(os.path.join(light, 'img', 'bg.png'), 40, 40, b'\xf0\xf0\xf0\xff')
rc, out = build(light, '--check')
check('warned, not refused: light picture under light text', rc == 0 and 'WARN contrast' in out and 'raise dim' in out, out)

# 2. A theme extending another user theme: the base's assets stay in its folder.
d2 = theme('neon-night', {'format': 2, 'id': 'neon-night', 'name': 'Neon Night', 'author': 'B', 'version': '1.0',
                          'min_nuubos': '1.1', 'extends': 'neon', 'moods': {'night': {'colors': {'background': '#000000'}}}})
rc, out = build(d2)
check('theme on a user theme', rc == 0, out)
tok2 = open(os.path.join(d2, 'compiled', 'tokens-night.conf')).read()
check('base assets from the base folder', 'font.ui=' + os.path.realpath(d) + '/fonts/Neon.ttf' in tok2 or 'font.ui=' + d + '/fonts/Neon.ttf' in tok2, tok2)
check('mood colours on the base first mood', 'accent=#ff2fa0' in tok2 and 'background=#000000' in tok2)

# 3. What must be refused.
def refused(name, doc, code, files=()):
    rc, out = build(theme(name, doc, files), '--check')
    check(f'refused: {name}', rc != 0 and f'ERR {code}' in out, out)

def warned(name, doc, code, files=()):
    rc, out = build(theme(name, doc, files), '--check')
    check(f'warned, not refused: {name}', rc == 0 and f'WARN {code}' in out, out)

warned('lowcontrast', base(id='lowcontrast', moods={'x': {'colors': {'text': '#30343b'}}}), 'contrast')
refused('escape', base(id='escape', fonts={'ui': '../../etc/passwd.ttf'}), 'asset')
refused('abs', base(id='abs', sounds={'back': '/usr/share/x.wav'}), 'asset')
np = theme('notpcm', base(id='notpcm', sounds={'back': 'b.wav'}))
wav(os.path.join(np, 'b.wav'), bits=8)
rc, out = build(np, '--check')
check('refused: 8 bit WAV', rc != 0 and 'not a 16 bit PCM WAV' in out, out)
refused('ogg', base(id='ogg', sounds={'back': 'b.ogg'}), 'asset', ['b.ogg'])
refused('missing', base(id='missing', fonts={'ui': 'fonts/none.ttf'}), 'asset')
refused('oldnuubos', base(id='oldnuubos', min_nuubos='9.0'), 'incompatible')
refused('badversion', base(id='badversion', version='one'), 'version')
refused('cycle', base(id='cycle', extends='cycle'), 'extends')
refused('nobase', base(id='nobase', extends='nothere'), 'extends')
refused('badvariant', base(id='badvariant', components={'game_card': {'variant': 'hologram'}}), 'component')
refused('badradius', base(id='badradius', components={'game_card': {'radius': 'giant'}}), 'value')
refused('badfocus', base(id='badfocus', components={'focus': {'variant': 'sparkle'}}), 'component')
refused('widefocus', base(id='widefocus', components={'focus': {'width': 20}}), 'value')
# Controls style (theming.md "Controls style").
STYLE = {'list_row': {'text': 'text', 'focus_text': '#ffffff', 'detail': 'text-dim', 'value': 'accent', 'border': 'border',
                      'border_w': 2, 'size': 19, 'weight': 700, 'font': 'title'},
         'button': {'text': 'text', 'focus_text': '#000000', 'border': 'accent', 'border_w': 1, 'weight': 800, 'font': 'ui'},
         'section_title': {'font': 'ui'}, 'chevron': {'size': 26},
         'toggle': {'off': 'border', 'knob': '#ffffff', 'knob_off': 'text-dim'},
         'slider': {'track': 'border', 'knob': 'accent', 'knob_shape': 'square', 'thickness': 8},
         'popup': {'border': 'accent', 'border_w': 2}, 'quick_menu': {'border': 'border', 'border_w': 1},
         'toast': {'text': 'text', 'border': 'accent', 'border_w': 2}}
st = theme('style', base(id='style', components=STYLE))
rc, out = build(st)
sc = open(os.path.join(st, 'compiled', 'components.conf')).read() if rc == 0 else ''
check('controls style compiles clean', rc == 0 and 'WARN' not in out, out)
check('controls style in components.conf', 'list_row.font=title' in sc and 'slider.knob_shape=square' in sc and 'toast.border_w=2' in sc, sc)
for n, comp in [('badrowsize', {'list_row': {'size': 40}}), ('badrowfont', {'list_row': {'font': 'comic'}}),
                ('badknob', {'slider': {'knob_shape': 'star'}}), ('badborderw', {'popup': {'border_w': 9}}),
                ('badtoggleoff', {'toggle': {'off': 'notacolor'}})]:
    refused(n, base(id=n, components=comp), 'value')
# Settings menu, page titles, app pages, the indicator and the keyboard.
MORE = {'settings_menu': {'fill': 'surface', 'focus_fill': 'accent', 'text': 'text', 'focus_text': '#000000', 'radius': 'small', 'font': 'title'},
        'page_title': {'color': 'accent', 'size': 30, 'weight': 800, 'font': 'ui'},
        'app_page': {'variant': 'solid', 'color': 'accent'},
        'osd': {'variant': 'pill', 'position': 'top', 'fill': 'surface', 'text': 'text', 'border': 'accent', 'border_w': 2, 'radius': 'large'},
        'keyboard': {'fill': 'surface', 'key': 'background', 'key_focus': 'accent', 'text': 'text', 'radius': 'tiny'},
        'quick_menu': {'side': 'right'}, 'toast': {'position': 'bottom_center'}}
mo = theme('more', base(id='more', components=MORE))
rc, out = build(mo)
mc = open(os.path.join(mo, 'compiled', 'components.conf')).read() if rc == 0 else ''
check('menu, title, app page, osd, keyboard compile clean', rc == 0 and 'WARN' not in out, out)
check('their keys in components.conf', 'osd.position=top' in mc and 'osd.radius.px=' in mc and 'quick_menu.side=right' in mc
      and 'keyboard.radius.px=' in mc and 'settings_menu.radius.px=' in mc, mc)
for n, comp in [('badosdpos', {'osd': {'position': 'left'}}), ('badtitlesize', {'page_title': {'size': 60}}),
                ('badside', {'quick_menu': {'side': 'top'}}), ('badtoastpos', {'toast': {'position': 'middle'}}),
                ('badosdvar', {'osd': {'variant': 'ring'}})]:
    refused(n, base(id=n, components=comp), 'value' if n not in ('badosdvar',) else 'component')
warned('hiddenfocus', base(id='hiddenfocus', components={'focus': {'color': '#16181c'}}), 'contrast')
refused('halfgradient', base(id='halfgradient', components={'background': {'variant': 'gradient', 'from': '#000000'}}), 'component')
warned('palegradient', base(id='palegradient', components={'background': {'variant': 'gradient', 'from': '#000000', 'to': '#e0e0e0'}}), 'contrast')
rc, out = build(theme('emptybar', base(id='emptybar', components={'top_bar': {'left': [], 'center': [], 'right': []}})))
check('a top bar with no items', rc == 0 and 'top_bar.zones=1' in open(os.path.join(t, 'emptybar', 'compiled', 'components.conf')).read(), out)
refused('badhint', base(id='badhint', components={'bottom_bar': {'right': ['jump']}}), 'component')
warned('crowdedhints', base(id='crowdedhints', components={'bottom_bar': {'center': ['find'], 'right': ['confirm', 'details', 'back', 'settings', 'menu']}}), 'offscreen')
rc, out = build(theme('rows', base(id='rows', screens={'home': {'rows': ['systems', 'recent']}})))
check('home rows in order', rc == 0 and 'home.rows.0=systems\nhome.rows.1=recent' in open(os.path.join(t, 'rows', 'compiled', 'screens.conf')).read(), out)
refused('nosystems', base(id='nosystems', screens={'home': {'rows': ['recent', 'apps']}}), 'essential')
refused('badrow', base(id='badrow', screens={'home': {'rows': ['systems', 'news']}}), 'screen')
warned('palerow', base(id='palerow', components={'list_row': {'fill': '#e0e0e0'}}), 'contrast')
refused('bigsection', base(id='bigsection', components={'section_title': {'size': 40}}), 'value')
refused('badchevron', base(id='badchevron', components={'chevron': {'variant': 'star'}}), 'component')
warned('paletoast', base(id='paletoast', components={'toast': {'fill': '#f0f0f0'}}), 'contrast')
refused('badtoast', base(id='badtoast', components={'toast': {'position': 'bottom'}}), 'value')
refused('badpanel', base(id='badpanel', components={'quick_menu': {'radius': 99}}), 'value')
refused('badavatar', base(id='badavatar', components={'user_picker': {'avatar': 'star'}}), 'value')
warned('palepicker', base(id='palepicker', components={'user_picker': {'focus_fill': '#eeeeee'}}), 'contrast')
warned('darktoggle', base(id='darktoggle', components={'toggle': {'color': '#101010'}}), 'contrast')
refused('badslider', base(id='badslider', components={'slider': {'variant': 'knob'}}), 'component')
rc, out = build(theme('pages', base(id='pages', screens={'game_list': {'params': {'columns': 4, 'info': False}}, 'game_details': {'params': {'cover': 'right'}}})))
sc = open(os.path.join(t, 'pages', 'compiled', 'screens.conf')).read() if rc == 0 else out
check('inner pages tuned', rc == 0 and 'game_list.params.columns=4' in sc and 'game_list.params.info=false' in sc and 'game_details.params.cover=right' in sc, sc)
refused('badcolumns', base(id='badcolumns', screens={'game_list': {'params': {'columns': 9}}}), 'value')
refused('baditem', base(id='baditem', components={'top_bar': {'left': ['weather']}}), 'component')
refused('twice', base(id='twice', components={'top_bar': {'left': ['clock'], 'right': ['clock']}}), 'component')
warned('crowded', base(id='crowded', components={'top_bar': {'center': ['clock'], 'right': ['user', 'controllers', 'audio', 'wifi', 'battery', 'battery_percent']}}), 'offscreen')
refused('badshader', base(id='badshader', games={'default': {'shader': {'id': 'custom.glsl'}}}), 'games')
DETAILS = {'elements': [
    {'id': 'band', 'kind': 'rect', 'size': [120, '100%'], 'fill': 'surface'},
    {'id': 'page', 'kind': 'list', 'bind': 'details', 'anchor': 'right', 'size': ['80%', '80%']},
    {'id': 'edge', 'kind': 'rect', 'anchor': 'left', 'pos': [124, 0], 'size': [6, '70%'], 'fill': 'accent'}]}
START = {'elements': [{'id': 'saves', 'kind': 'list', 'bind': 'saves', 'anchor': 'center', 'size': ['90%', '70%']}]}
rc, out = build(theme('innerfree', base(id='innerfree', screens={'game_details': DETAILS, 'start_game': START})))
lay = open(os.path.join(t, 'innerfree', 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else out
check('inner pages laid out freely', rc == 0 and '\tgame_details\tband\t' in lay and '\tstart_game\tsaves\t\tlist\t' in lay, lay)
refused('nodetails', base(id='nodetails', screens={'game_details': {'elements': [DETAILS['elements'][0]]}}), 'essential')
# The Theme Studio's basics on elements (opacity, border, shadow, weight, align).
STUDIO = lambda **e: {'home': {'elements': [
    {'id': 'content', 'kind': 'list', 'bind': 'rows', 'layout': 'carousel', 'pos': [0, 60], 'size': ['100%', 360]},
    dict({'id': 'x', 'kind': 'rect', 'fill': 'accent', 'pos': [10, 10], 'size': [40, 40]}, **e)]}}
rc, out = build(theme('studio', base(id='studio', screens=STUDIO(opacity=0.5, border='text', border_w=2, shadow=6))))
check('studio basics accepted', rc == 0 and 'ERR' not in out, out)
refused('opacity0', base(id='opacity0', screens=STUDIO(opacity=0)), 'value')
refused('badalign', base(id='badalign', screens=STUDIO(align='middle')), 'value')
refused('heavy', base(id='heavy', screens=STUDIO(weight=1000)), 'value')
# Comic game cards and caption-box section titles (theming.md "Game card styling").
COMIC = {'game_card': {'ink': '#0b0918', 'ink_width': 4, 'offset': 7, 'texture': 'img/star.png', 'caption': True,
                       'caption_fill': 'accent', 'caption_ink': '#0b0918', 'sticker': 'img/frame.png', 'tilt': -2},
         'section_title': {'fill': '#ffd23f', 'color': '#0b0918'}}
rc, out = build(theme('comic', base(id='comic', components=COMIC), ['img/star.png', 'img/frame.png']), '--check')
check('comic cards accepted', rc == 0 and 'ERR' not in out, out)
rc, out = build(theme('shaped', base(id='shaped', components={'game_card': {'frame': 'img/frame.png', 'window': [10, 19, 80, 62],
    'frame_on_top': False, 'aspect': 0.8, 'lift': 14}}), ['img/frame.png']), '--check')
check('shaped cards accepted', rc == 0 and 'ERR' not in out, out)
refused('badwindow', base(id='badwindow', components={'game_card': {'window': [50, 0, 60, 100]}}), 'value')
refused('badaspect', base(id='badaspect', components={'game_card': {'aspect': 3}}), 'value')
refused('biglift', base(id='biglift', components={'game_card': {'lift': 40}}), 'value')
refused('bigoffset', base(id='bigoffset', components={'game_card': {'ink': '#000000', 'offset': 20}}), 'value')
refused('badcaption', base(id='badcaption', components={'game_card': {'caption': 'yes'}}), 'value')
refused('nosticker', base(id='nosticker', components={'game_card': {'sticker': 'img/gone.png'}}), 'asset')
warned('dimcaption', base(id='dimcaption', components={'section_title': {'fill': '#ffd23f', 'color': '#ffe27a'}}), 'contrast')
refused('textdecor', base(id='textdecor', games={'default': {'bezel': {'decor': [{'at': 'left', 'text': 'Hi'}]}}}), 'games')
refused('badgap', base(id='badgap', games={'default': {'bezel': {'decor': [{'at': 'left', 'logo': True, 'min_gap': -4}]}}}), 'games')
refused('badedge', base(id='badedge', games={'default': {'bezel': {'edge': {'left': {'image': 'img/star.png'}}}}}), 'games', ['img/star.png'])
refused('badtint', base(id='badtint', games={'default': {'bezel': {'tint': 'purplish'}}}), 'games')
refused('noedge', base(id='noedge', games={'default': {'bezel': {'edge': {'top': {'height': 40}}}}}), 'games')
refused('talledge', base(id='talledge', games={'default': {'bezel': {'edge': {'top': {'image': 'img/star.png', 'height': 900}}}}}), 'games', ['img/star.png'])
refused('badstand', base(id='badstand', games={'default': {'bezel': {'decor': [{'at': 'left', 'logo': True, 'stand': 'yes'}]}}}), 'games')
off = json.loads(json.dumps(GRID)); off['elements'][3]['pos'] = [200, 8]
warned('offscreen', base(id='offscreen', screens={'game_list': off}), 'offscreen', ['img/star.png'])
tiny = json.loads(json.dumps(GRID)); tiny['elements'][1]['font_size'] = 8
warned('tinytext', base(id='tinytext', screens={'game_list': tiny}), 'readability', ['img/star.png'])
nolist = json.loads(json.dumps(GRID)); nolist['elements'] = nolist['elements'][:2]
refused('nolist', base(id='nolist', screens={'game_list': nolist}), 'essential')
refused('qmfree', base(id='qmfree', screens={'quick_menu': GRID}), 'screen', ['img/star.png'])
# Everything is an element (theming.md): bars "theme", every bar item and
# hint as an element, the list without titles / info, the grid's columns.
EVERY = {'home': {'bars': 'theme', 'elements': [
    {'id': 'content', 'kind': 'list', 'bind': 'rows', 'layout': 'carousel', 'pos': [0, 50], 'size': ['100%', 380], 'titles': False, 'info': False},
    {'id': 'user', 'kind': 'user', 'pos': [16, 8], 'size': [220, 34]},
    {'id': 'clock', 'kind': 'clock', 'anchor': 'top', 'pos': [0, 8], 'size': [120, 34], 'align': 'center'},
    {'id': 'controllers', 'kind': 'controllers', 'anchor': 'top-right', 'pos': [-198, 8], 'size': [110, 34], 'align': 'right'},
    {'id': 'audio', 'kind': 'audio', 'anchor': 'top-right', 'pos': [-160, 8], 'size': [36, 34]},
    {'id': 'wifi', 'kind': 'wifi', 'anchor': 'top-right', 'pos': [-122, 8], 'size': [36, 34]},
    {'id': 'pct', 'kind': 'battery_percent', 'anchor': 'top-right', 'pos': [-60, 8], 'size': [60, 34]},
    {'id': 'battery', 'kind': 'battery', 'anchor': 'top-right', 'pos': [-16, 8], 'size': [44, 34]},
    {'id': 'cover', 'kind': 'cover', 'pos': [16, 300], 'size': [120, 120], 'radius': 12},
    {'id': 'name', 'kind': 'text', 'bind': 'game.name', 'pos': [150, 300], 'size': [300, 32], 'font_size': 24},
    {'id': 'last', 'kind': 'text', 'bind': 'game.last_played', 'pos': [150, 336], 'size': [300, 24]},
    {'id': 'play', 'kind': 'hint', 'bind': 'confirm', 'anchor': 'bottom-left', 'pos': [16, -8], 'size': [150, 36]},
    {'id': 'set', 'kind': 'hint', 'bind': 'settings', 'anchor': 'bottom-right', 'pos': [-16, -8], 'size': [150, 36], 'align': 'right'}]},
    'game_list': {'bars': 'theme', 'elements': [
    {'id': 'content', 'kind': 'list', 'bind': 'games', 'layout': 'grid', 'pos': ['4%', 48], 'size': ['92%', 376], 'columns': 4, 'info': False}]}}
ev = theme('every', base(id='every', screens=EVERY))
rc, out = build(ev)
scr = open(os.path.join(ev, 'compiled', 'screens.conf')).read() if rc == 0 else ''
lay = open(os.path.join(ev, 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('every piece an element compiles clean', rc == 0 and 'WARN' not in out, out)
check('bars theme in screens.conf', 'home.bars=theme' in scr and 'game_list.bars=theme' in scr, scr)
check('list titles / info / columns as P rows', 'P\thome\tcontent\ttitles\tfalse' in lay and 'P\tgame_list\tcontent\tcolumns\t4' in lay, lay)
check('bar items and hints as E rows', all(f'\t{k}\t' in lay for k in ('user', 'controllers', 'audio', 'wifi', 'battery_percent', 'hint', 'cover')), lay)
# New From Scratch (pages.js): every page only its list, no bars.
SCRATCH = {p: {'bars': 'theme', 'elements': [dict(id='content', kind='list', bind=b, pos=[0, 24], size=['100%', 432], **({'layout': l} if l else {}))]}
           for p, b, l in (('home', 'rows', 'carousel'), ('game_list', 'games', 'grid'), ('game_details', 'details', None), ('start_game', 'saves', None))}
rc, out = build(theme('scratch', base(id='scratch', screens=SCRATCH)), '--check')
check('New From Scratch compiles clean', rc == 0 and 'WARN' not in out, out)
nohint = json.loads(json.dumps(EVERY)); nohint['home']['elements'][11].pop('bind')
refused('hintnobind', base(id='hintnobind', screens=nohint), 'layout')
badbars = json.loads(json.dumps(EVERY)); badbars['home']['bars'] = 'none'
refused('badbars', base(id='badbars', screens=badbars), 'value')
badtitles = json.loads(json.dumps(EVERY)); badtitles['home']['elements'][0]['titles'] = 'no'
refused('badtitles', base(id='badtitles', screens=badtitles), 'value')
badcols = json.loads(json.dumps(EVERY)); badcols['game_list']['elements'][0]['columns'] = 9
refused('badcolumns', base(id='badcolumns', screens=badcols), 'value')
# Home engine (theming.md): several lists, any source and layout, card
# templates with the card's own data, a list following another.
ENGINE = {'home': {'bars': 'theme', 'elements': [
    {'id': 'sys', 'kind': 'list', 'bind': 'systems', 'layout': 'wheel', 'pos': [0, 50], 'size': [240, 380], 'item': [200, 60], 'focus_scale': 1.1, 'wrap': True, 'nav': {'right': 'games'}},
    {'id': 'games', 'kind': 'list', 'bind': 'games', 'scope': 'follow:sys', 'layout': 'grid', 'columns': 3, 'pos': ['40%', 50], 'size': ['58%', 380], 'item': [110, 160], 'gap': 10, 'ring': False,
     'template': [{'id': 'c', 'kind': 'cover', 'pos': [0, 0], 'size': ['100%', '100%'], 'radius': 10},
                  {'id': 'sel', 'kind': 'rect', 'fill': 'accent', 'pos': [0, 0], 'size': ['100%', 6], 'visible_when': 'focused'},
                  {'id': 't', 'kind': 'text', 'bind': 'item.title', 'pos': [4, 130], 'size': ['96%', 26], 'font_size': 12}]},
    {'id': 'apps', 'kind': 'list', 'bind': 'apps', 'layout': 'hero', 'direction': 'horizontal', 'pos': [0, 440], 'size': ['100%', 40]}]}}
eg = theme('engine', base(id='engine', screens=ENGINE))
rc, out = build(eg)
lay = open(os.path.join(eg, 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('Home engine compiles clean', rc == 0 and 'WARN' not in out, out)
check('engine list properties as P rows', 'P\thome\tgames\tscope\tfollow:sys' in lay and 'P\thome\tsys\tnav.right\tgames' in lay and 'P\thome\tgames\titem.0\t110' in lay, lay)
check('card template inside the card', 'E\thome\tt\tgames\ttext\t4.00\t130.00' in lay, lay)
# A text in the theme's title font, in capitals (Gazette's headline).
TF = json.loads(json.dumps(ENGINE)); TF['home']['elements'].append({'id': 'hl', 'kind': 'text', 'bind': 'game.name', 'pos': [0, 0], 'size': [200, 30], 'font': 'title', 'uppercase': True})
tf = theme('textfont', base(id='textfont', screens=TF))
rc, out = build(tf)
lay = open(os.path.join(tf, 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('text font and capitals as P rows', rc == 0 and 'WARN' not in out and 'P\thome\thl\tfont\ttitle' in lay and 'P\thome\thl\tuppercase\ttrue' in lay, out + lay)
badtf = json.loads(json.dumps(TF)); badtf['home']['elements'][-1]['font'] = 'comic'
refused('badtextfont', base(id='badtextfont', screens=badtf), 'value')
# A font file of the theme on an element (the Studio's catalogue copies
# its pick into fonts/), and a bar piece's own icon.
FF = json.loads(json.dumps(TF)); FF['home']['elements'][-1]['font'] = 'fonts/Pick.ttf'
FF['home']['elements'].append({'id': 'bat', 'kind': 'battery', 'pos': [300, 8], 'size': [90, 34], 'show': 'both', 'icon': 'img/bat.png'})
ff = theme('elfont', base(id='elfont', screens=FF), ['fonts/Pick.ttf', 'img/bat.png'])
rc, out = build(ff)
lay = open(os.path.join(ff, 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('element font file and bar icon as P rows', rc == 0 and 'WARN' not in out and 'P\thome\thl\tfont\tfonts/Pick.ttf' in lay and 'P\thome\tbat\ticon\timg/bat.png' in lay, out + lay)
refused('elfontgone', base(id='elfontgone', screens=FF), 'asset', ['img/bat.png'])
badfx = json.loads(json.dumps(FF)); badfx['home']['elements'][-2]['font'] = 'fonts/Pick.woff'
refused('elfontext', base(id='elfontext', screens=badfx), 'asset', ['fonts/Pick.woff', 'img/bat.png'])
badic = json.loads(json.dumps(FF)); badic['home']['elements'][-2]['icon'] = 'img/bat.png'
refused('iconontext', base(id='iconontext', screens=badic), 'value', ['fonts/Pick.ttf', 'img/bat.png'])
badup = json.loads(json.dumps(TF)); badup['home']['elements'][-1]['uppercase'] = 'yes'
refused('baduppercase', base(id='baduppercase', screens=badup), 'value')
# Game Details as parts (theming.md "Game Details parts"): no list, the
# actions are the essential piece; the parts belong to game_details only.
PARTS = {'game_details': {'elements': [
    {'id': 'bg', 'kind': 'backdrop', 'pos': [0, 0], 'size': ['100%', '100%'], 'opacity': 0.5},
    {'id': 'cover', 'kind': 'cover', 'pos': [20, 60], 'size': [160, 220], 'radius': 12},
    {'id': 'title', 'kind': 'text', 'bind': 'game.name', 'pos': ['32%', 60], 'size': ['64%', 36], 'font_size': 24},
    {'id': 'info', 'kind': 'text', 'bind': 'game.meta', 'pos': ['32%', 100], 'size': ['64%', 20], 'font_size': 13},
    {'id': 'chips', 'kind': 'chips', 'pos': ['32%', 126], 'size': ['64%', 30]},
    {'id': 'desc', 'kind': 'description', 'pos': ['32%', 160], 'size': ['64%', 200], 'font_size': 14},
    {'id': 'acts', 'kind': 'actions', 'pos': [20, 300], 'size': [160, 160], 'direction': 'vertical', 'labels': True, 'gap': 6},
    {'id': 'cap', 'kind': 'caption', 'pos': ['32%', 380], 'size': ['64%', 22], 'font_size': 13}]}}
pt = theme('parts', base(id='parts', screens=PARTS))
rc, out = build(pt)
lay = open(os.path.join(pt, 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('Game Details parts compile clean', rc == 0 and 'WARN' not in out, out)
check('actions part rows', 'P\tgame_details\tacts\tdirection\tvertical' in lay and '\tactions\t' in lay, lay)
noacts = json.loads(json.dumps(PARTS)); noacts['game_details']['elements'] = [x for x in noacts['game_details']['elements'] if x['kind'] != 'actions']
refused('noactions', base(id='noactions', screens=noacts), 'essential')
badadir = json.loads(json.dumps(PARTS)); badadir['game_details']['elements'][6]['direction'] = 'diagonal'
refused('badactdir', base(id='badactdir', screens=badadir), 'value')
# A system's games by the engine: a wheel with the theme's card; a list
# without layout is nuubOS's grid.
LIB = {'game_list': {'elements': [{'id': 'games', 'kind': 'list', 'bind': 'games', 'layout': 'wheel', 'pos': ['3%', 60], 'size': ['94%', 360],
    'item': [300, 60], 'template': [{'id': 'nm', 'kind': 'text', 'bind': 'item.title', 'pos': ['5%', '20%'], 'size': ['90%', '60%'], 'font_size': 18}]}]}}
lb = theme('libengine', base(id='libengine', screens=LIB))
rc, out = build(lb)
ll = open(os.path.join(lb, 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('game list engine compiles clean', rc == 0 and 'WARN' not in out, out)
check('game list engine rows', 'P\tgame_list\tgames\tlayout\twheel' in ll and 'E\tgame_list\tnm\tgames\ttext' in ll, ll)
nolay = theme('nolayout', base(id='nolayout', screens={'game_list': {'elements': [{'id': 'content', 'kind': 'list', 'bind': 'games', 'pos': [0, 50], 'size': ['100%', 380]}]}}))
rc, out = build(nolay, '--check')
check('a list without layout is nuubOS\'s', rc == 0, out)
# Start Game as parts.
SG = {'start_game': {'elements': [{'id': 'saves', 'kind': 'list', 'bind': 'saves', 'pos': [0, 330], 'size': ['100%', 140]},
    {'id': 'pv', 'kind': 'save_preview', 'pos': ['20%', 60], 'size': ['60%', 250], 'radius': 16},
    {'id': 'nm', 'kind': 'text', 'bind': 'game.name', 'pos': [20, 14], 'size': [400, 36], 'font_size': 24}]}}
sg = theme('sgparts', base(id='sgparts', screens=SG))
rc, out = build(sg)
check('Start Game parts compile clean', rc == 0 and 'WARN' not in out, out)
pvhome = json.loads(json.dumps(ENGINE)); pvhome['home']['elements'].append({'id': 'pv', 'kind': 'save_preview', 'pos': [0, 0], 'size': [100, 40]})
refused('previewonhome', base(id='previewonhome', screens=pvhome), 'layout')
warned('systemlist', base(id='systemlist', screens={'system_list': {'elements': [{'id': 's', 'kind': 'list', 'bind': 'systems', 'pos': [0, 50], 'size': ['100%', 380]}]}}), 'system_list')
onhome = json.loads(json.dumps(ENGINE)); onhome['home']['elements'].append({'id': 'a', 'kind': 'actions', 'pos': [0, 0], 'size': [100, 40]})
refused('actionsonhome', base(id='actionsonhome', screens=onhome), 'layout')
noscope = json.loads(json.dumps(ENGINE)); del noscope['home']['elements'][1]['scope']
refused('noscope', base(id='noscope', screens=noscope), 'layout')
badscope = json.loads(json.dumps(ENGINE)); badscope['home']['elements'][1]['scope'] = 'everything'
refused('badscope', base(id='badscope', screens=badscope), 'value')
baditem = json.loads(json.dumps(ENGINE)); baditem['home']['elements'][0]['item'] = [200]
refused('baditem', base(id='baditem', screens=baditem), 'value')
badscale = json.loads(json.dumps(ENGINE)); badscale['home']['elements'][0]['focus_scale'] = 3
refused('badscale', base(id='badscale', screens=badscale), 'value')
badnav = json.loads(json.dumps(ENGINE)); badnav['home']['elements'][0]['nav'] = {'north': 'games'}
refused('badnav', base(id='badnav', screens=badnav), 'value')
# Round 3 (2026-12-24): the d-pad reaches every list (Terminal's systems
# wheel wrapped down forever, collections and apps never got the focus).
TRAP = {'home': {'bars': 'theme', 'elements': [
    {'id': 'a', 'kind': 'list', 'bind': 'systems', 'layout': 'list', 'wrap': True, 'pos': [0, 40], 'size': ['100%', 200]},
    {'id': 'b', 'kind': 'list', 'bind': 'apps', 'layout': 'carousel', 'pos': [0, 300], 'size': ['100%', 120]}]}}
warned('dpadtrap', base(id='dpadtrap', screens=TRAP), 'home/b: the d-pad never reaches this list')
FREE = json.loads(json.dumps(TRAP)); FREE['home']['elements'][0]['nav'] = {'down': 'b'}
rc, out = build(theme('dpadnamed', base(id='dpadnamed', screens=FREE)), '--check')
check('a nav naming the list frees it', rc == 0 and 'never reaches' not in out, out)
# Covers on or off per list.
CV = json.loads(json.dumps(FREE)); CV['home']['elements'][1]['covers'] = False
rc, out = build(theme('covers', base(id='covers', screens=CV)))
lay = open(os.path.join(t, 'covers', 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('covers false as a P row', rc == 0 and 'WARN' not in out and 'P\thome\tb\tcovers\tfalse' in lay, out + lay)
badcv = json.loads(json.dumps(CV)); badcv['home']['elements'][1]['covers'] = 'no'
refused('badcovers', base(id='badcovers', screens=badcv), 'value')
# Shapes like a slide editor's: a star with a gradient, a hint as icon only.
SH = json.loads(json.dumps(FREE)); SH['home']['elements'] += [
    {'id': 'st', 'kind': 'rect', 'shape': 'star', 'fill': 'accent', 'fill2': 'surface', 'gradient': 'diagonal', 'border': 'text', 'border_w': 2, 'pos': [300, 10], 'size': [40, 40]},
    {'id': 'ln', 'kind': 'rect', 'shape': 'line', 'fill': 'text', 'border_w': 3, 'pos': [0, 260], 'size': ['100%', 12]},
    {'id': 'hc', 'kind': 'hint', 'bind': 'confirm', 'show': 'icon', 'color': 'accent', 'font_size': 18, 'pos': [10, 440], 'size': [120, 30]}]
rc, out = build(theme('shapes', base(id='shapes', screens=SH)))
lay = open(os.path.join(t, 'shapes', 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('shapes, gradient and hint style compile clean', rc == 0 and 'WARN' not in out and 'P\thome\tst\tshape\tstar' in lay and 'P\thome\thc\tshow\ticon' in lay, out + lay)
for k, v in (('shape', 'blob'), ('gradient', 'radial'), ('fill2', 'nocolour')):
    bad = json.loads(json.dumps(SH)); bad['home']['elements'][2][k] = v
    refused('badshape-' + k, base(id='badshape-' + k, screens=bad), 'value')
badshow = json.loads(json.dumps(SH)); badshow['home']['elements'][4]['show'] = 'text'
refused('badshow', base(id='badshow', screens=badshow), 'value')
# Controls round 3: checkbox toggles, knobs, separators, decorations.
rc, out = build(theme('controls3', base(id='controls3', components={
    'toggle': {'variant': 'checkbox', 'width': 50, 'height': 26, 'knob_size': 20, 'knob_off_size': 14, 'border': 'text', 'border_w': 2, 'icon': 'check', 'shadow': 4},
    'slider': {'knob_size': 20, 'radius': 0, 'knob_border': 'accent', 'knob_border_w': 2},
    'list_row': {'separator': 'surface', 'uppercase': True},
    'section_title': {'decoration': 'line', 'decoration_color': 'accent', 'letter_spacing': 2, 'font': 'ui'},
    'button': {'size': 18, 'uppercase': True, 'shadow': 6},
    'top_bar': {'text': 'accent', 'size': 20, 'weight': 700, 'uppercase': True},
    'bottom_bar': {'show': 'label', 'size': 14}})), '--check')
check('controls round 3 compile clean', rc == 0 and 'WARN' not in out, out)
for name, comp in (('togglewide', {'toggle': {'width': 200}}), ('toggleicon', {'toggle': {'icon': 'x'}}),
                   ('barshow', {'bottom_bar': {'show': 'x'}}), ('rowupper', {'list_row': {'uppercase': 'yes'}})):
    rc, out = build(theme(name, base(id=name, components=comp)), '--check')
    check(f'not accepted: {name}', 'ERR' in out or 'WARN' in out, out)
# Round 4 (2026-12-24, element by element): hidden elements, picture fit,
# a text's box, the shadows' colours, shapes inside a card.
R4 = json.loads(json.dumps(FREE)); R4['home']['elements'] += [
    {'id': 'gone', 'kind': 'text', 'text': 'x', 'hidden': True, 'pos': [0, 0], 'size': [100, 20]},
    {'id': 'tx', 'kind': 'text', 'text': 'Long words', 'wrap': True, 'valign': 'top', 'letter_spacing': 2, 'text_shadow': 'background', 'pos': [0, 250], 'size': [200, 40]},
    {'id': 'pic', 'kind': 'rect', 'shape': 'hexagon', 'gradient': 'down', 'fill2': 'surface', 'shadow': 6, 'shadow_color': '#ff000080', 'pos': [300, 250], 'size': [40, 40]}]
R4['home']['elements'][1]['item'] = [100, 100]
R4['home']['elements'][1]['template'] = [{'id': 'cc', 'kind': 'cover', 'fit': 'stretch', 'border': 'accent', 'border_w': 2, 'pos': [0, 0], 'size': ['100%', '100%']},
                                         {'id': 'cs', 'kind': 'rect', 'shape': 'star', 'fill': 'accent', 'pos': [0, 0], 'size': [20, 20], 'hidden': True}]
rc, out = build(theme('round4', base(id='round4', screens=R4)))
lay = open(os.path.join(t, 'round4', 'compiled', 'layout-4x3.tsv')).read() if rc == 0 else ''
check('round 4 options compile clean', rc == 0 and 'WARN' not in out, out)
check('hidden elements are not laid out', '\tgone\t' not in lay and '\tcs\t' not in lay and '\ttx\t' in lay, lay)
check('round 4 options as P rows', 'P\thome\ttx\tvalign\ttop' in lay and 'P\thome\tcc\tfit\tstretch' in lay and 'P\thome\tpic\tshadow_color\t#ff000080' in lay
      and 'P\thome\ttx\ttext_shadow\tbackground' in lay, lay)
for k, v in (('fit', 'zoom'), ('valign', 'middle'), ('wrap', 'yes'), ('letter_spacing', 20), ('text_shadow', 'nocolour'), ('hidden', 'no')):
    bad = json.loads(json.dumps(R4)); bad['home']['elements'][3][k] = v
    refused('bad4-' + k, base(id='bad4-' + k, screens=bad), 'value')
big = theme('bigimg', base(id='bigimg', preview='p.png'))
png(os.path.join(big, 'p.png'), 5000, 2)
rc, out = build(big, '--check')
check('refused: image over 4096', rc != 0 and 'ERR budget' in out, out)
os.makedirs(os.path.join(t, 'link'), exist_ok=True)
os.symlink('/etc/hostname', os.path.join(t, 'link', 'x.ttf'))
refused('link', base(id='link', fonts={'ui': 'x.ttf'}), 'asset')
fake = theme('fakefont', base(id='fakefont', fonts={'ui': 'f.otf'}))
open(os.path.join(fake, 'f.otf'), 'wb').write(b'not a font')
rc, out = build(fake, '--check')
check('refused: not a font', rc != 0 and 'not a single font' in out, out)

# 4. Warnings, not errors.
rc, out = build(theme('warn', base(id='warn', futurefield=1, components={'game_card': {'states': {'focused': {'opacity': 0.7}}}})), '--check')
check('unknown field and states warn only', rc == 0 and 'WARN unknown field futurefield' in out and 'game_card.states ignored' in out, out)
check('--check writes nothing', not os.path.exists(os.path.join(t, 'warn', 'compiled')))
# The format promises only what the console draws: what it does not is refused.
refused('tilecard', base(id='tilecard', components={'game_card': {'variant': 'tile'}}), 'component')
refused('compactkb', base(id='compactkb', components={'keyboard': {'variant': 'compact'}}), 'component')
refused('hiddenbar', base(id='hiddenbar', components={'top_bar': {'variant': 'hidden'}}), 'component')
refused('sheetpopup', base(id='sheetpopup', components={'popup': {'variant': 'sheet'}}), 'component')
warned('splash', base(id='splash', components={'splash': {'variant': 'default'}}), 'component splash ignored')
rc, out = build(theme('qmsheet', base(id='qmsheet', components={'quick_menu': {'variant': 'sheet', 'border': 'accent', 'border_w': 2}})), '--check')
check('quick menu sheet is clean', rc == 0 and 'WARN' not in out, out)

# 4b. Per-system art: a background and a logo for one system.
sa = theme('sysart', base(id='sysart', components={
    'background': {'variant': 'gradient', 'from': '#101830', 'to': 'background', 'systems': {'snes': 'img/bg-snes.png'}},
    'system_logo': {'variant': 'image', 'images': {'snes': 'img/logo-snes.png'}}}), files=['img/bg-snes.png', 'img/logo-snes.png'])
rc, out = build(sa)
sc = os.path.join(sa, 'compiled')
comp = open(os.path.join(sc, 'components.conf')).read() if rc == 0 else ''
check('per-system background compiles per class', rc == 0 and 'background.system.snes.' in comp
      and any(f.startswith('background-') and f.endswith('-snes.jpg') for f in os.listdir(sc)), out)
check('system logo images are kept', 'system_logo.images.snes=' in comp, comp or out)
refused('sysbad', base(id='sysbad', components={'background': {'systems': {'snes': 'img/none.png'}}}), 'asset')
refused('sysid', base(id='sysid', components={'background': {'systems': {'../x': 'img/a.png'}}}), 'value', files=['img/a.png'])
warned('logonoimg', base(id='logonoimg', components={'system_logo': {'variant': 'image'}}), 'system_logo.variant image')
warned('persys', base(id='persys', components={'background': {'variant': 'per_system'}}), 'background.variant per_system')

# 5. A failed build keeps the previous compiled theme.
bad = base(fonts={'ui': 'fonts/gone.ttf'})
json.dump(bad, open(os.path.join(d, 'theme.json'), 'w'))
rc, out = build(d)
check('failed rebuild keeps the old compiled theme', rc != 0 and os.path.exists(os.path.join(c, 'tokens-pink.conf')))

# 5b. A format 1 Mood takes the format 2 colours from the default theme.
p = subprocess.run([exe, '--themes', builtins, os.path.join(builtins, 'ember'), os.path.join(t, 'ember-out')], capture_output=True, text=True)
rc, out = p.returncode, p.stdout
check('format 1 Mood inherits the new colours', rc == 0 and 'notice=#ffc94a' in open(os.path.join(t, 'ember-out', 'tokens.conf')).read(), out)

# 6. Every built-in compiles.
for b in sorted(os.listdir(builtins)):
    rc, out = build(os.path.join(builtins, b), '--check')
    check(f'built-in {b}', rc == 0 and 'WARN' not in out, out)
    # What a built-in places stays between nuubOS's bars (50 and 52 units):
    # Kapow's last row was under the bottom bar (2026-12-26).
    f = os.path.join(builtins, b, 'theme.json')
    pages = json.load(open(f)).get('screens', {}) if os.path.exists(f) else {}
    for page, sc in pages.items():
        for e in sc.get('elements', []) if 'bars' not in sc else []:
            if e['kind'] in ('list', 'text', 'actions', 'caption', 'chips', 'description', 'cover') and not isinstance(e['pos'][1], str):
                end = e['pos'][1] + e['size'][1]
                check(f"built-in {b}: {page} {e['id']} between the bars", e['pos'][1] >= 40 and end <= 430, f"{e['pos'][1]}..{end}")
    # A picture across the whole screen reaches both sides on a TV too: Jingle's
    # lights ended before them (user, 2026-12-26).
    for page, sc in pages.items():
        for e in sc.get('elements', []):
            if e['kind'] == 'image' and e['size'][0] == '100%' and not isinstance(e['size'][1], str):
                w, h = struct.unpack('>II', open(os.path.join(builtins, b, e['image']), 'rb').read(24)[16:])
                need = 1920 / (e['size'][1] * 1080 / 480)
                check(f"built-in {b}: {page} {e['id']} as wide as a TV", e.get('fit') == 'stretch' or e.get('fit') == 'cover' and w / h >= need, f'{w}x{h}, needs {need:.1f}')

shutil.rmtree(t)
print('theme compiler: %s' % ('FAIL' if fails else 'PASS'))
sys.exit(1 if fails else 0)
