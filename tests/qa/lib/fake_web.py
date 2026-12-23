"""Static server for the web panel with an empty fake admind (WEB-H).

Serves the www folder; every /api/ call answers 200 with {} (session
valid, no data), /api/events an empty event stream. Enough for the panel
to sign in, build its rail and render every page's frame, so a script that
does not parse or throws while loading shows up as a browser console error.

The theme editor's source (theme_source) is a small free-layout theme, so
the Theme Studio draws its canvas, layers and panels (#/themes/qa; qa2 has
no layout of its own: its scenes open taken apart);
studio.view answers a console map and /api/studio.png a picture, so the
live view draws the screen and its parts (#/themes/qa/live).

usage: python3 -I fake_web.py WWW_DIR PORT
"""
import base64
import http.server
import json
import sys

ROOT, PORT = sys.argv[1], int(sys.argv[2])
THEME = {
    'format': 2, 'id': 'qa', 'name': 'QA', 'extends': 'nuubos',
    'moods': {'main': {'name': 'QA', 'colors': {'accent': '#ff7a2f'}}},
    'components': {'background': {'variant': 'gradient', 'from': 'background', 'to': 'surface', 'angle': 160}},
    'screens': {'home': {'elements': [
        {'id': 'band', 'kind': 'rect', 'fill': 'surface', 'radius': 12, 'pos': [20, 50], 'size': [300, 120]},
        {'id': 'content', 'kind': 'list', 'bind': 'rows', 'pos': [0, 60], 'size': ['100%', 360]},
        {'id': 'title', 'kind': 'text', 'text': 'QA', 'font_size': 28, 'color': 'accent', 'pos': [400, 8], 'size': [200, 34]},
    ]}},
    'overrides': {'1:1': {'title': {'pos': [300, 8]}}},
}


MAP = {'w': 720, 'h': 720, 'scale': 1.0, 'screen': 'home', 'page': 'home', 'parts': [
    {'p': 'top_bar', 'x': 600, 'y': 8, 'w': 40, 'h': 24},
    {'p': 'section_title', 'x': 24, 'y': 60, 'w': 300, 'h': 28},
    {'p': 'game_card', 'x': 24, 'y': 100, 'w': 160, 'h': 200},
    {'p': 'game_card', 'x': 200, 'y': 100, 'w': 160, 'h': 200},
    {'p': 'focus', 'x': 20, 'y': 96, 'w': 168, 'h': 208},
    {'p': 'el:band', 'x': 22, 'y': 75, 'w': 337, 'h': 135},
    {'p': 'el:content', 'x': 0, 'y': 90, 'w': 720, 'h': 540},
    {'p': 'bottom_bar', 'x': 24, 'y': 690, 'w': 90, 'h': 24},
]}
# 1x1 PNG
PNG = base64.b64decode('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==')


# The console's Content-Security-Policy (lighttpd.conf): found 2026-12-23,
# without it here the Studio's inline styles passed the test and were
# blocked on the console.
CSP = ("default-src 'self'; img-src 'self' data: blob:; style-src 'self'; script-src 'self'; font-src 'self'; "
       "connect-src 'self'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'")


class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header('Content-Security-Policy', CSP)
        super().end_headers()

    def __init__(self, *a, **k):
        super().__init__(*a, directory=ROOT, **k)

    def log_message(self, *a):
        pass

    def api(self):
        if self.path.startswith('/api/events'):
            self.send_response(200)
            self.send_header('Content-Type', 'text/event-stream')
            self.end_headers()
            return
        body = b'{}'
        ctype = 'application/json'
        if self.command == 'POST':
            n = int(self.headers.get('Content-Length') or 0)
            try:
                op = json.loads(self.rfile.read(n) or b'{}').get('op', '')
            except ValueError:
                op = ''
            if op == 'studio.view':
                body = json.dumps({'ok': True, 'map': MAP, 'stamp': 1}).encode()
            if op == 'theme.duplicate':
                body = json.dumps({'ok': True, 'id': 'qa-copy'}).encode()
        if self.path.startswith('/api/studio.png'):
            body, ctype = PNG, 'image/png'
        if self.path.startswith('/api/get?t=themes'):
            # The editor's start: a built-in theme and one of the user's.
            body = json.dumps({'list': [
                ['nuubos', 'nuubOS', 'nuubOS', '1.0', '1', '/usr/share/nuubos/themes/nuubos', 'main'],
                ['qa', 'QA', 'QA', '1.0', '0', '/userdata/themes/qa', 'main']], 'selected': 'nuubos'}).encode()
        if self.path.startswith('/api/get?t=theme_source'):
            # nuubOS's own theme draws no free layout; qa2 is a fresh
            # theme on it, so the Studio shows Home taken apart.
            doc = THEME
            if 'id=nuubos' in self.path:
                doc = {'format': 2, 'id': 'nuubos', 'name': 'nuubOS', 'moods': {'main': {'name': 'nuubOS', 'colors': {}}}}
            elif 'id=qa2' in self.path:
                doc = {'format': 2, 'id': 'qa2', 'name': 'QA2', 'extends': 'nuubos', 'moods': {'main': {'name': 'QA2', 'colors': {'accent': '#22d3ee'}}}}
            body = json.dumps({'json': json.dumps(doc, indent=2)}).encode()
        self.send_response(200)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path.startswith('/api/'):
            return self.api()
        return super().do_GET()

    do_POST = api
    do_PUT = api


http.server.ThreadingHTTPServer(('127.0.0.1', PORT), Handler).serve_forever()
