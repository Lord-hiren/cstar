#!/usr/bin/env python3
"""tests/http/echo_server.py — the local HTTP server behind the http_local check.

Binds 127.0.0.1 on a free port, prints "PORT <n>" (flushed) on stdout, then
serves until it is killed. tests/run_tests.sh and tests/run_tests_windows.sh
start it, point tests/http/client.cst.in at it, and compare the client's
output with tests/http/expected.out: the same file on Linux (libcurl) and on
Windows (WinHTTP), so both must send and receive the same bytes (SPEC §5.11.8).

Only what the client controls is echoed — the method, the path, the headers
cstar sends or the program gives, and the body — never headers an HTTP library
adds on its own (Host, Connection, Content-Length, Transfer-Encoding).
Standard library only.
"""
import http.server
import sys

# Headers echoed by /echo, in this order; "-" when absent, values of repeated
# headers joined with " | ".
ECHOED = ("Content-Type", "Accept", "User-Agent", "X-Test", "X-Other")

BIG = b"0123456789abcdef" * 18750  # 300,000 bytes


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"  # keep-alive, as the clients expect

    def log_message(self, *args):
        pass

    def _send(self, code, body, extra=()):
        self.send_response(code)
        self.send_header("Content-Type", "text/plain; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        for name, value in extra:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def _read_body(self):
        if self.headers.get("Transfer-Encoding", "").lower() == "chunked":
            data = b""
            while True:
                size = int(self.rfile.readline().split(b";")[0].strip(), 16)
                if size == 0:
                    while self.rfile.readline() not in (b"\r\n", b"\n", b""):
                        pass
                    return data
                data += self.rfile.read(size)
                self.rfile.readline()
        length = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(length) if length else b""

    def _route(self, method):
        body = self._read_body()
        path = self.path
        if path == "/echo" or path.startswith("/echo?"):
            lines = [method + " " + path]
            for name in ECHOED:
                values = self.headers.get_all(name) or ["-"]
                lines.append(name + ": " + " | ".join(values))
            lines.append("body-length: " + str(len(body)))
            self._send(200, ("\n".join(lines) + "\n").encode("utf-8") + body)
        elif path == "/status/404":
            self._send(404, b"not found")
        elif path == "/redirect":
            self._send(302, b"moved", [("Location", "/echo")])
        elif path == "/utf8":
            self._send(200, "héllo wörld ✓ 日本\n".encode("utf-8"))
        elif path == "/big":
            self._send(200, BIG)
        else:
            self._send(404, b"no route")

    def do_GET(self):
        self._route("GET")

    def do_POST(self):
        self._route("POST")


def main():
    # Threads: a client keeps a connection alive while it may open another.
    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    print("PORT %d" % server.server_address[1], flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
