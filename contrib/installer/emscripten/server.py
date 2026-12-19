#!/usr/bin/env python3
import argparse
from http.server import HTTPServer, SimpleHTTPRequestHandler
import functools
import os
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

class COOPHandler(SimpleHTTPRequestHandler):
    def __init__(self, *args, scene=None, **kwargs):
        self.scene = scene
        super().__init__(*args, **kwargs)

    def send_head(self):
        url = urlsplit(self.path)
        if url.path == "/local-scene":
            if self.scene is None or parse_qs(url.query).get("file") != [self.scene.as_uri()]:
                self.send_error(404, "Local scene not configured")
                return None
        elif url.path != "/scene.vengi" or self.scene is None:
            return super().send_head()
        try:
            stream = self.scene.open("rb")
        except OSError:
            self.send_error(404, "Local scene unavailable")
            return None
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Length", str(os.fstat(stream.fileno()).st_size))
        self.end_headers()
        return stream

    def end_headers(self):
        # Add COOP/COEP headers for cross-origin isolation
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        super().end_headers()

def run_server(port, directory, scene=None):
    handler = functools.partial(COOPHandler, directory=directory, scene=scene)
    httpd = HTTPServer(("localhost", port), handler)
    print(f"Serving {directory!r} on http://localhost:{port}")
    httpd.serve_forever()

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="HTTP server with COOP/COEP headers")
    parser.add_argument(
        "-d", "--directory",
        default=".",
        help="Directory to serve (default: current directory)"
    )
    parser.add_argument(
        "-p", "--port",
        type=int,
        default=8000,
        help="Port number (default: 8000)"
    )
    parser.add_argument("--scene", type=Path, help="Serve this local VENGI file at /scene.vengi or by its file URL")
    args = parser.parse_args()

    if args.scene is not None:
        args.scene = args.scene.absolute()
        if not args.scene.is_file():
            parser.error("--scene must point to a readable file")
    run_server(args.port, args.directory, args.scene)
