"""Static server for the web panel with an empty fake admind (WEB-H).

Serves the www folder; every /api/ call answers 200 with {} (session
valid, no data), /api/events an empty event stream. Enough for the panel
to sign in, build its rail and render every page's frame, so a script that
does not parse or throws while loading shows up as a browser console error.

usage: python3 -I fake_web.py WWW_DIR PORT
"""
import http.server
import sys

ROOT, PORT = sys.argv[1], int(sys.argv[2])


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
