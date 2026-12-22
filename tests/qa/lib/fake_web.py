"""Static server for the web panel with an empty fake admind (WEB-H).

Serves the www folder; every /api/ call answers 200 with {} (session
valid, no data), /api/events an empty event stream. Enough for the panel
to sign in, build its rail and render every page's frame, so a script that
does not parse or throws while loading shows up as a browser console error.

The theme editor's source (theme_source) is a small free-layout theme, so
the Theme Studio draws its canvas, layers and panels (#/themes/qa).

usage: python3 -I fake_web.py WWW_DIR PORT
"""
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


class Handler(http.server.SimpleHTTPRequestHandler):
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
        if self.path.startswith('/api/get?t=theme_source'):
            body = json.dumps({'json': json.dumps(THEME, indent=2)}).encode()
        self.send_response(200)
        self.send_header('Content-Type', 'application/json')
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
