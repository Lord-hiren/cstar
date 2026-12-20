#!/usr/bin/env python3
"""Python side of the tcp_python check (tests/run_tests.sh, SPEC §5.11.12).

  peer.py server        listens on 127.0.0.1 (a free port, printed as
                        "PORT <n>"), accepts one connection, reads until the
                        other side shuts down, sends every byte back, closes;
                        prints "python server <bytes>".
  peer.py client PORT   connects, sends DATA, shuts down its sending side,
                        reads the echo until the end of the stream; prints
                        "python client <bytes> <same as sent>".

DATA is bytes 0..255 repeated to 4 MiB, the same bytes tests/tcp/client.cst
builds. Every wait is bounded by a 20-second timeout.
"""
import socket
import sys

DATA = bytes(range(256)) * 16384


def read_all(s):
    parts = []
    while True:
        p = s.recv(1 << 20)
        if not p:
            return b"".join(parts)
        parts.append(p)


def server():
    with socket.create_server(("127.0.0.1", 0)) as lis:
        lis.settimeout(20)
        print("PORT", lis.getsockname()[1], flush=True)
        conn, _ = lis.accept()
        with conn:
            conn.settimeout(20)
            got = read_all(conn)
            conn.sendall(got)
    print("python server", len(got), flush=True)


def client(port):
    with socket.create_connection(("127.0.0.1", port), timeout=20) as s:
        s.sendall(DATA)
        s.shutdown(socket.SHUT_WR)
        got = read_all(s)
    print("python client", len(got), got == DATA, flush=True)


if __name__ == "__main__":
    if sys.argv[1:2] == ["server"]:
        server()
    elif sys.argv[1:2] == ["client"] and len(sys.argv) == 3:
        client(int(sys.argv[2]))
    else:
        sys.exit("usage: peer.py server | peer.py client PORT")
