"""Small stateless target for examples/scenario.json. It never writes data."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def handle_request(self):
        size = int(self.headers.get("Content-Length", 0))
        data = self.rfile.read(size)
        marker = self.headers.get("X-Example")
        media = self.headers.get("Content-Type")
        route = (self.command, self.path)
        if route in (("GET", "/ready"), ("GET", "/items"), ("DELETE", "/items/1")):
            valid = not data and marker is None and media is None
        elif route == ("POST", "/items"):
            valid = marker == "create" and media == "application/json" and data == b'{"id":1}'
        elif route == ("PUT", "/items/1"):
            valid = marker == "replace" and media == "text/plain" and data == b"updated"
        elif route == ("PATCH", "/items/1"):
            valid = marker is None and media == "application/merge-patch+json" and data == b'{"stock":2}'
        else:
            self.send_error(404)
            return
        self.send_response(204 if valid else 400)
        self.send_header("Content-Length", "0")
        self.end_headers()

    do_GET = do_POST = do_PUT = do_PATCH = do_DELETE = handle_request


ThreadingHTTPServer(("0.0.0.0", 8080), Handler).serve_forever()
