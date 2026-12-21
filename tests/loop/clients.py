#!/usr/bin/env python3
"""Python side of the loop_python check (tests/run_tests.sh, SPEC §5.11.13).

  clients.py PORT   starts 50 threads that connect to 127.0.0.1:PORT at
                    once; each sends its own 64 KiB in random pieces (1 byte
                    to 8 KiB, with short pauses), shuts down its sending
                    side and reads the echo until the end of the stream.
                    Prints "50 ok" when every echo matches what was sent,
                    else one line per failed client.

Every wait is bounded by a 20-second timeout.
"""
import random
import socket
import sys
import threading
import time

N = 50
SIZE = 64 * 1024


def client(i, port, results):
    rnd = random.Random(i)
    data = bytes(rnd.randrange(256) for _ in range(SIZE))
    try:
        s = socket.create_connection(("127.0.0.1", port), timeout=20)
        s.settimeout(20)
        got = []

        def reader():
            while True:
                p = s.recv(65536)
                if not p:
                    return
                got.append(p)

        r = threading.Thread(target=reader)
        r.start()
        off = 0
        while off < SIZE:
            n = rnd.randint(1, 8192)
            s.sendall(data[off:off + n])
            off += n
            if rnd.random() < 0.1:
                time.sleep(0.001)
        s.shutdown(socket.SHUT_WR)
        r.join(20)
        s.close()
        back = b"".join(got)
        results[i] = "ok" if back == data else "client %d: %d bytes back, %s" % (
            i, len(back), "a prefix" if data.startswith(back) else "different")
    except Exception as e:  # report every failure, never hang
        results[i] = "client %d: %s" % (i, e)


def main():
    port = int(sys.argv[1])
    results = [None] * N
    threads = [threading.Thread(target=client, args=(i, port, results)) for i in range(N)]
    for t in threads:
        t.start()
    for t in threads:
        t.join(25)
    bad = [r if r is not None else "client %d: no result" % i
           for i, r in enumerate(results) if r != "ok"]
    if bad:
        print("\n".join(bad))
    else:
        print("%d ok" % N)


if __name__ == "__main__":
    main()
