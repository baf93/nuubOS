"""Static HTTP server for tests/update.sh that honours "Range: bytes=N-"
like GitHub Releases (http.server answers every range with 200 and the
whole file, which hides what a resume keeps). Run: range_server.py PORT,
from the directory to serve. A file ".stall" there makes the next file
request send half of its data and then nothing (a connection dropped while
the console slept); each request's Range goes to ".requests"."""
import os
import sys
import time
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer


class Handler(SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_GET(self):
        path = self.translate_path(self.path)
        if os.path.isfile(path) and not self.path.endswith(".sig") and not self.path.endswith(".manifest"):
            with open(".requests", "a") as log:
                log.write("%s %s\n" % (self.path, self.headers.get("Range", "-")))
            if os.path.exists(".stall"):
                os.unlink(".stall")
                f = self.send_head()
                if f:
                    data = f.read()
                    f.close()
                    self.wfile.write(data[: len(data) // 2])
                    self.wfile.flush()
                    time.sleep(90)
                return
        super().do_GET()

    def send_head(self):
        spec = self.headers.get("Range", "")
        path = self.translate_path(self.path)
        if not spec.startswith("bytes=") or not os.path.isfile(path):
            return super().send_head()
        start = int(spec[6:].split("-")[0])
        size = os.path.getsize(path)
        if start >= size:
            self.send_response(416)
            self.send_header("Content-Range", "bytes */%d" % size)
            self.send_header("Content-Length", "0")
            self.end_headers()
            return None
        f = open(path, "rb")
        f.seek(start)
        self.send_response(206)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Range", "bytes %d-%d/%d" % (start, size - 1, size))
        self.send_header("Content-Length", str(size - start))
        self.end_headers()
        return f


ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1])), Handler).serve_forever()
