#!/usr/bin/env python3
"""EMU-12: what the cores say their buttons do, against the approved table
(tests/qa/expect/pad-map.txt) and the names the Controls page shows (emud's
pad_layouts).   pad_map.py LOGDIR EMUD.C EXPECTED [NEW]
NEW: where to write the table read now (copy it over EXPECTED to approve)."""
import os, re, sys

RETRO = {'B Button (Down)': 'menu_confirm', 'A Button (Right)': 'menu_back', 'X Button (Top)': 'face_north',
         'Y Button (Left)': 'face_west', 'L Button (Shoulder)': 'l1', 'R Button (Shoulder)': 'r1',
         'L2 Button (Trigger)': 'l2', 'R2 Button (Trigger)': 'r2', 'L3 Button (Thumb)': 'l3',
         'R3 Button (Thumb)': 'r3', 'Start Button': 'settings', 'Select Button': 'select'}
STRINGS = {'#1459': 'Cross', '#1460': 'Circle', '#1461': 'Triangle', '#1462': 'Square'}
ARROWS = {'\\u2190': 'Left', '\\u2191': 'Up', '\\u2192': 'Right', '\\u2193': 'Down'}
# Genesis Plus GX names every Sega pad's buttons as the Mega Drive's.
SAME = {('1', 'B'), ('2', 'C')}
# retro8 (not the default) has PICO-8's two buttons the other way round.
SKIP = {('pico8', 'retro8')}

logs, emud, expected = sys.argv[1:4]
src = open(emud).read()
block = src[src.index('} pad_layouts[]'):src.index('static const char pad_generic[]')]
layouts = {}
for m in re.finditer(r'\{ "([^"]*)",\s*((?:"[^"]*"\s*)+)\}', block):
    pairs = [p.split(':', 1) for p in ''.join(re.findall(r'"([^"]*)"', m[2])).split(',')]
    for system in m[1].split():
        layouts[system] = {k: STRINGS.get(v, v) for k, v in pairs}

lines, bad = [], 0
def fail(text):
    global bad
    bad += 1
    print('  FAIL ' + text)

plain = lambda t: re.sub(r'^button', '', re.sub(r'[^a-z0-9]', '', t.lower()))
for name in sorted(os.listdir(logs)):
    system, core = name.split('.', 1)
    now, port = {}, 0
    for line in open(os.path.join(logs, name), errors='replace'):
        if 'SET_INPUT_DESCRIPTORS' in line:
            now, port = {}, 0
        elif re.search(r'Port (\d+):', line):
            port = int(re.search(r'Port (\d+):', line)[1])
        m = re.search(r'"(.*)" => "(.*)"', line)
        if m and port == 1 and m[1] in RETRO:
            now[RETRO[m[1]]] = m[2]
    lines.append('\t'.join([system, core] + [f'{k}={now[k]}' for k in RETRO.values() if k in now]))
    for control, label in layouts.get(core, layouts.get(system, {})).items():
        for code, word in ARROWS.items():
            label = label.replace(code, word)
        if now and label and (system, core) not in SKIP and not plain(now.get(control, '')).startswith(plain(label)) \
                and (label, now.get(control)) not in SAME:
            fail(f'{system}, {core}: the Controls page says {control} is "{label}", the core "{now.get(control, "nothing")}"')

if len(sys.argv) > 4:
    open(sys.argv[4], 'w').write('\n'.join(lines) + '\n')
want = {tuple(l.split('\t')[:2]): l for l in open(expected).read().splitlines() if l and l[0] != '#'} \
    if os.path.exists(expected) else {}
for l in lines:
    key = tuple(l.split('\t')[:2])
    if key not in want:
        fail(f'{" ".join(key)}: not in the approved table')
    elif want[key] != l:
        fail(f'{" ".join(key)} changed:\n         was {want[key]}\n         now {l}')
print(f'  {len(lines)} cores read, {bad} problems')
sys.exit(bad > 0)
