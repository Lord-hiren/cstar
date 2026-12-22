/* bench/tools/httpload.c: a keep-alive HTTP/1.1 load generator for bench/run-server.sh (Phase 19).
 *
 * One thread drives --conns connections: with epoll on Linux (each socket registered once), poll()
 * on other POSIX systems and WSAPoll on Windows. Each connection keeps one request in flight (no
 * pipelining), so a run measures request handling, not just the server's parser.
 * Every reply is parsed (status line, headers, a Content-Length body; chunked replies are errors) and
 * checked: the status, the body byte for byte against --expect-body, and the Content-Type against
 * --expect-type when given. Latencies go into a log-linear histogram (1 us steps below 1 ms, then 512
 * steps per power of two up to ~30 s), so memory stays fixed however many requests are sent.
 *
 *   httpload --port P --path /plain --expect-body 'Hello, World!' [--host 127.0.0.1] [--conns 50]
 *            [--requests 200000] [--warmup 0] [--method GET] [--body TEXT] [--content-type T]
 *            [--expect-status 200] [--expect-type T] [--timeout 10]
 * --expect-file PATH reads the expected body from a file instead (for bodies too big for argv).
 *
 * Output (stdout, one line):
 *   requests=N errors=E seconds=S rps=R p50_us=A p90_us=B p99_us=C max_us=D
 * Warm-up requests are sent and checked first but not timed. Any error (a wrong status, body or type,
 * a connection the server closes, a malformed reply, no progress for --timeout seconds) is counted,
 * described once on stderr, and makes the exit code 1. Usage errors exit 2.
 *
 * Build: clang -std=c11 -O2 -o httpload httpload.c                       (Linux)
 *        x86_64-w64-mingw32-clang -std=c11 -O2 -o httpload.exe httpload.c -lws2_32   (Windows)
 */
#ifdef _WIN32
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0600
#  endif
#  define WIN32_LEAN_AND_MEAN
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <windows.h>
#else
#  define _POSIX_C_SOURCE 200809L
#  include <errno.h>
#  include <fcntl.h>
#  include <netdb.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <poll.h>
#  include <signal.h>
#  include <sys/socket.h>
#  include <sys/types.h>
#  include <time.h>
#  include <unistd.h>
#  ifdef __linux__
#    include <sys/epoll.h>
#  endif
#endif

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the OS layer ---------------------------------------------------------------------------- */

#ifdef _WIN32
typedef SOCKET sock_t;
typedef WSAPOLLFD pollfd_t;
#  define BAD_SOCK INVALID_SOCKET
#else
typedef int sock_t;
typedef struct pollfd pollfd_t;
#  define BAD_SOCK (-1)
#endif

static uint64_t now_ns(void) {
#ifdef _WIN32
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    uint64_t f = (uint64_t)freq.QuadPart, v = (uint64_t)c.QuadPart;
    return (v / f) * 1000000000u + (v % f) * 1000000000u / f;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
#endif
}

static void net_init(void) {
#ifdef _WIN32
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "httpload: WSAStartup failed\n");
        exit(1);
    }
#else
    signal(SIGPIPE, SIG_IGN);   /* a send to a closed connection is an error, not a fatal signal */
#endif
}

static void net_close(sock_t fd) {
#ifdef _WIN32
    closesocket(fd);
#else
    close(fd);
#endif
}

static int net_nonblock(sock_t fd) {
#ifdef _WIN32
    u_long one = 1;
    return ioctlsocket(fd, FIONBIO, &one) == 0;
#else
    int fl = fcntl(fd, F_GETFL, 0);
    return fl >= 0 && fcntl(fd, F_SETFL, fl | O_NONBLOCK) == 0;
#endif
}

/* > 0 bytes moved, 0 the peer closed (recv only), -1 would block, -2 a real error */
static long net_send(sock_t fd, const char *p, size_t n) {
#ifdef _WIN32
    int r = send(fd, p, n > INT_MAX ? INT_MAX : (int)n, 0);
    if (r == SOCKET_ERROR) return WSAGetLastError() == WSAEWOULDBLOCK ? -1 : -2;
    return r;
#else
    ssize_t r = send(fd, p, n, 0);
    if (r < 0) {
        if (errno == EAGAIN || errno == EINTR) return -1;
#  if EWOULDBLOCK != EAGAIN
        if (errno == EWOULDBLOCK) return -1;
#  endif
        return -2;
    }
    return (long)r;
#endif
}

static long net_recv(sock_t fd, char *p, size_t n) {
#ifdef _WIN32
    int r = recv(fd, p, n > INT_MAX ? INT_MAX : (int)n, 0);
    if (r == SOCKET_ERROR) return WSAGetLastError() == WSAEWOULDBLOCK ? -1 : -2;
    return r;
#else
    ssize_t r = recv(fd, p, n, 0);
    if (r < 0) {
        if (errno == EAGAIN || errno == EINTR) return -1;
#  if EWOULDBLOCK != EAGAIN
        if (errno == EWOULDBLOCK) return -1;
#  endif
        return -2;
    }
    return (long)r;
#endif
}

#ifndef __linux__   /* Linux waits with epoll (watch_wait below) */
static int net_poll(pollfd_t *fds, size_t n, int timeout_ms) {
#ifdef _WIN32
    return WSAPoll(fds, (ULONG)n, timeout_ms);
#else
    int r = poll(fds, (nfds_t)n, timeout_ms);
    if (r < 0 && errno == EINTR) return 0;
    return r;
#endif
}
#endif

/* ---- options --------------------------------------------------------------------------------- */

static const char *opt_host = "127.0.0.1";
static const char *opt_port = NULL;
static const char *opt_method = "GET";
static const char *opt_path = NULL;
static const char *opt_body = NULL;
static const char *opt_ctype = "application/json";
static const char *opt_expect_body = NULL;
static size_t expect_len;
static const char *opt_expect_type = NULL;
static long opt_conns = 50, opt_requests = 200000, opt_warmup = 0, opt_status = 200, opt_timeout = 10;

static void usage(const char *why) {
    fprintf(stderr,
            "httpload: %s\n"
            "usage: httpload --port P --path /p (--expect-body TEXT | --expect-file PATH) [--host H] [--conns N]\n"
            "                [--requests N] [--warmup N] [--method M] [--body TEXT] [--content-type T]\n"
            "                [--expect-status N] [--expect-type T] [--timeout S]\n",
            why);
    exit(2);
}

static long parse_count(const char *name, const char *v, long lo, long hi) {
    char *end = NULL;
    long n = strtol(v, &end, 10);
    if (end == v || *end != '\0' || n < lo || n > hi) {
        fprintf(stderr, "httpload: %s must be a whole number from %ld to %ld, got '%s'\n", name, lo, hi, v);
        exit(2);
    }
    return n;
}

static char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "httpload: cannot open --expect-file '%s'\n", path);
        exit(2);
    }
    size_t cap = 65536, n = 0;
    char *b = malloc(cap);
    for (;;) {
        if (!b) {
            fprintf(stderr, "httpload: out of memory\n");
            exit(1);
        }
        n += fread(b + n, 1, cap - n, f);
        if (n < cap) break;
        cap *= 2;
        b = realloc(b, cap);
    }
    fclose(f);
    *len = n;
    return b;
}

static void parse_args(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 >= argc) usage("every option takes a value");
        const char *v = argv[++i];
        if (strcmp(a, "--host") == 0) opt_host = v;
        else if (strcmp(a, "--port") == 0) opt_port = v;
        else if (strcmp(a, "--method") == 0) opt_method = v;
        else if (strcmp(a, "--path") == 0) opt_path = v;
        else if (strcmp(a, "--body") == 0) opt_body = v;
        else if (strcmp(a, "--content-type") == 0) opt_ctype = v;
        else if (strcmp(a, "--expect-body") == 0) {
            if (opt_expect_body) usage("give --expect-body or --expect-file once");
            opt_expect_body = v;
            expect_len = strlen(v);
        } else if (strcmp(a, "--expect-file") == 0) {
            if (opt_expect_body) usage("give --expect-body or --expect-file once");
            opt_expect_body = read_file(v, &expect_len);
        } else if (strcmp(a, "--expect-type") == 0) opt_expect_type = v;
        else if (strcmp(a, "--conns") == 0) opt_conns = parse_count(a, v, 1, 10000);
        else if (strcmp(a, "--requests") == 0) opt_requests = parse_count(a, v, 1, 2000000000L);
        else if (strcmp(a, "--warmup") == 0) opt_warmup = parse_count(a, v, 0, 2000000000L);
        else if (strcmp(a, "--expect-status") == 0) opt_status = parse_count(a, v, 100, 599);
        else if (strcmp(a, "--timeout") == 0) opt_timeout = parse_count(a, v, 1, 3600);
        else {
            fprintf(stderr, "httpload: unknown option '%s'\n", a);
            usage("see the options below");
        }
    }
    if (!opt_port) usage("--port is required");
    if (!opt_path || opt_path[0] != '/') usage("--path is required and must start with '/'");
    if (!opt_expect_body) usage("--expect-body or --expect-file is required (every reply is checked)");
}

/* ---- the latency histogram ------------------------------------------------------------------- */

#define H_LIN 1024u              /* 0..1023 us: one bucket per microsecond */
#define H_SUB 512u               /* then 512 buckets per power of two */
#define H_EXP 15u                /* up to 1023 << 15 us, about 33 s */
#define H_BUCKETS (H_LIN + H_EXP * H_SUB)

static uint64_t hist[H_BUCKETS];
static uint64_t hist_count, hist_max_us;

static unsigned bucket_of(uint64_t us) {
    if (us < H_LIN) return (unsigned)us;
    unsigned e = 0;
    uint64_t m = us;
    while (m >= 1024u) { m >>= 1; e++; }          /* m in [512, 1024), e >= 1 */
    unsigned b = H_LIN + (e - 1u) * H_SUB + (unsigned)(m - 512u);
    return b < H_BUCKETS ? b : H_BUCKETS - 1u;
}

static uint64_t bucket_low(unsigned b) {
    if (b < H_LIN) return b;
    unsigned e = (b - H_LIN) / H_SUB + 1u;
    uint64_t m = (uint64_t)((b - H_LIN) % H_SUB) + 512u;
    return m << e;
}

static void hist_add(uint64_t ns) {
    uint64_t us = ns / 1000u;
    hist[bucket_of(us)]++;
    hist_count++;
    if (us > hist_max_us) hist_max_us = us;
}

/* the lower bound of the bucket holding the value at rank ceil(p * count) */
static uint64_t hist_pct(double p) {
    if (hist_count == 0) return 0;
    uint64_t rank = (uint64_t)((double)hist_count * p);
    if ((double)rank < (double)hist_count * p) rank++;
    if (rank < 1) rank = 1;
    uint64_t seen = 0;
    for (unsigned b = 0; b < H_BUCKETS; b++) {
        seen += hist[b];
        if (seen >= rank) return bucket_low(b);
    }
    return hist_max_us;
}

/* ---- connections and replies ----------------------------------------------------------------- */

enum { C_IDLE, C_SEND, C_RECV, C_DEAD };

typedef struct {
    sock_t fd;
    size_t idx;             /* its place in conns[] */
    int state;
    int want_write;         /* readiness asked for: 1 writable (a send would block), 0 readable */
    size_t sent;            /* bytes of the request already sent */
    char *buf;              /* the reply received so far */
    size_t len, cap, scan;  /* scan: where the next search for the end of the head starts */
    uint64_t t0;            /* when the request in flight was started */
} conn_t;

static char *req_text;
static size_t req_len;

static uint64_t n_errors, n_status, n_body, n_type, n_closed, n_proto, n_stalled;
static int described;

static void describe(const char *what, const char *detail, size_t detail_len) {
    if (described) return;
    described = 1;
    fprintf(stderr, "httpload: first error: %s", what);
    if (detail) {
        size_t n = detail_len > 300 ? 300 : detail_len;
        fprintf(stderr, ": '");
        fwrite(detail, 1, n, stderr);
        fprintf(stderr, "'%s", detail_len > n ? " (cut)" : "");
    }
    fprintf(stderr, "\n");
}

static int ieq(const char *a, size_t alen, const char *b) {
    size_t blen = strlen(b);
    if (alen != blen) return 0;
    for (size_t i = 0; i < alen; i++) {
        unsigned char x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x >= 'A' && x <= 'Z') x = (unsigned char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (unsigned char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}

static const char *find_crlf2(const char *p, size_t n) {
    for (size_t i = 0; i + 3 < n; i++)
        if (p[i] == '\r' && p[i + 1] == '\n' && p[i + 2] == '\r' && p[i + 3] == '\n') return p + i;
    return NULL;
}

static void kill_conn(conn_t *c) {
    if (c->state != C_DEAD) {
        net_close(c->fd);
        c->state = C_DEAD;
    }
}

/* outcome of looking at the receive buffer */
enum { R_MORE, R_DONE, R_FATAL };

/* Parses one complete reply in c->buf. Counts a wrong status/body/type as an error but keeps the
 * connection (the reply itself was well formed); a malformed reply or a close request is fatal. */
static int parse_reply(conn_t *c) {
    size_t from = c->scan > 3 ? c->scan - 3 : 0;
    const char *end = find_crlf2(c->buf + from, c->len - from);
    if (!end) {
        c->scan = c->len;
        if (c->len > 65536) {
            n_proto++;
            describe("reply head over 64 KiB", c->buf, c->len);
            return R_FATAL;
        }
        return R_MORE;
    }
    size_t head_len = (size_t)(end - c->buf);
    const char *p = c->buf;
    /* status line: HTTP/1.x NNN reason */
    if (head_len < 12 || memcmp(p, "HTTP/1.", 7) != 0 || p[8] != ' ' ||
        p[9] < '0' || p[9] > '9' || p[10] < '0' || p[10] > '9' || p[11] < '0' || p[11] > '9') {
        n_proto++;
        describe("malformed status line", p, head_len);
        return R_FATAL;
    }
    int status = (p[9] - '0') * 100 + (p[10] - '0') * 10 + (p[11] - '0');
    long clen = -1;
    int close_after = 0;
    const char *ctype = NULL;
    size_t ctype_len = 0;
    const char *line = memchr(p, '\n', head_len);
    while (line && (size_t)(line - p) < head_len) {
        line++;                                            /* start of the next header line */
        const char *eol = memchr(line, '\r', head_len - (size_t)(line - p));
        if (!eol) eol = p + head_len;
        const char *colon = memchr(line, ':', (size_t)(eol - line));
        if (!colon) {
            if (eol > line) {
                n_proto++;
                describe("header line without ':'", line, (size_t)(eol - line));
                return R_FATAL;
            }
            break;
        }
        size_t name_len = (size_t)(colon - line);
        const char *v = colon + 1;
        while (v < eol && (*v == ' ' || *v == '\t')) v++;
        const char *ve = eol;
        while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t')) ve--;
        size_t v_len = (size_t)(ve - v);
        if (ieq(line, name_len, "content-length")) {
            long n = 0;
            if (v_len == 0 || v_len > 12) n = -1;
            for (size_t i = 0; i < v_len && n >= 0; i++) {
                if (v[i] < '0' || v[i] > '9') n = -1;
                else n = n * 10 + (v[i] - '0');
            }
            if (n < 0 || (clen >= 0 && clen != n)) {
                n_proto++;
                describe("bad Content-Length", v, v_len);
                return R_FATAL;
            }
            clen = n;
        } else if (ieq(line, name_len, "transfer-encoding")) {
            n_proto++;
            describe("Transfer-Encoding in a reply (only Content-Length bodies are expected)", v, v_len);
            return R_FATAL;
        } else if (ieq(line, name_len, "connection")) {
            if (ieq(v, v_len, "close")) close_after = 1;
        } else if (ieq(line, name_len, "content-type")) {
            ctype = v;
            ctype_len = v_len;
        }
        line = memchr(eol, '\n', head_len - (size_t)(eol - p));
    }
    if (clen < 0) {
        if (status == 204 || status == 304) clen = 0;
        else {
            n_proto++;
            describe("reply without Content-Length", p, head_len);
            return R_FATAL;
        }
    }
    size_t need = head_len + 4 + (size_t)clen;
    if (c->len < need) {
        /* the head is complete but the body is not: the next search must find this same head end
           again (a scan past it could stop inside the body), so restart it at the head end */
        c->scan = head_len;
        return R_MORE;
    }
    if (c->len > need) {
        n_proto++;
        describe("bytes after the reply (none were asked for)", c->buf + need, c->len - need);
        return R_FATAL;
    }
    const char *body = c->buf + head_len + 4;
    if (status != opt_status) {
        n_errors++;
        n_status++;
        describe("unexpected status line", p, head_len);
    } else if ((size_t)clen != expect_len || memcmp(body, opt_expect_body, expect_len) != 0) {
        n_errors++;
        n_body++;
        describe("body differs from --expect-body", body, (size_t)clen);
    } else if (opt_expect_type && !(ctype && ctype_len == strlen(opt_expect_type) &&
                                    memcmp(ctype, opt_expect_type, ctype_len) == 0)) {
        n_errors++;
        n_type++;
        describe("Content-Type differs from --expect-type", ctype ? ctype : "(none)",
                 ctype ? ctype_len : 6);
    }
    if (close_after) {
        n_proto++;
        describe("the server asked to close the connection (keep-alive expected)", p, head_len);
        return R_FATAL;
    }
    c->len = 0;
    c->scan = 0;
    return R_DONE;
}

/* ---- the driver ------------------------------------------------------------------------------ */

static conn_t *conns;
static size_t n_conns;

static void fatal(const char *what) {
    fprintf(stderr, "httpload: %s\n", what);
    exit(1);
}

/* Readiness. Linux: epoll, each socket registered once (readable), switched to writable only while a
 * send would block, so a request costs one send and one recv. Elsewhere: poll()/WSAPoll over the
 * connections that have a request in flight, rebuilt on every wait. watch_wait() fills idx/ev with
 * ready connections (ev in POLLIN/POLLOUT/POLLERR/POLLHUP terms) and returns how many, 0 on timeout. */
#ifdef __linux__
static int ep_fd = -1;

static void watch_init(void) {
    ep_fd = epoll_create1(EPOLL_CLOEXEC);
    if (ep_fd < 0) fatal("epoll_create1 failed");
}

static void watch_set(conn_t *c, int want_write, int add) {
    struct epoll_event e;
    memset(&e, 0, sizeof e);
    e.events = want_write ? EPOLLOUT : EPOLLIN;
    e.data.u64 = c->idx;
    if (epoll_ctl(ep_fd, add ? EPOLL_CTL_ADD : EPOLL_CTL_MOD, c->fd, &e) != 0) fatal("epoll_ctl failed");
    c->want_write = want_write;
}

static int watch_wait(size_t *idx, short *ev, int timeout_ms) {
    struct epoll_event es[256];
    int n = epoll_wait(ep_fd, es, 256, timeout_ms);
    if (n < 0) {
        if (errno == EINTR) return 0;
        fatal("epoll_wait failed");
    }
    for (int k = 0; k < n; k++) {
        short v = 0;
        if (es[k].events & EPOLLIN) v |= POLLIN;
        if (es[k].events & EPOLLOUT) v |= POLLOUT;
        if (es[k].events & EPOLLERR) v |= POLLERR;
        if (es[k].events & EPOLLHUP) v |= POLLHUP;
        idx[k] = (size_t)es[k].data.u64;
        ev[k] = v;
    }
    return n;
}
#else
static pollfd_t *pfds;
static size_t *pfd_who;

static void watch_init(void) {
    pfds = calloc(n_conns, sizeof *pfds);
    pfd_who = calloc(n_conns, sizeof *pfd_who);
    if (!pfds || !pfd_who) fatal("out of memory");
}

static void watch_set(conn_t *c, int want_write, int add) {
    (void)add;                       /* poll() is told on every wait */
    c->want_write = want_write;
}

static int watch_wait(size_t *idx, short *ev, int timeout_ms) {
    size_t np = 0;
    for (size_t i = 0; i < n_conns; i++) {
        conn_t *c = &conns[i];
        if (c->state != C_SEND && c->state != C_RECV) continue;
        pfds[np].fd = c->fd;
        pfds[np].events = (short)(c->want_write ? POLLOUT : POLLIN);
        pfds[np].revents = 0;
        pfd_who[np] = i;
        np++;
    }
    int pr = net_poll(pfds, np, timeout_ms);
    if (pr < 0) fatal("poll failed");
    int n = 0;
    for (size_t k = 0; k < np && pr > 0; k++) {
        if (pfds[k].revents == 0) continue;
        idx[n] = pfd_who[k];
        ev[n] = pfds[k].revents;
        n++;
    }
    return n;
}
#endif

static sock_t connect_one(void) {
    struct addrinfo hints, *res = NULL, *ai;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int gr = getaddrinfo(opt_host, opt_port, &hints, &res);
    if (gr != 0) {
        fprintf(stderr, "httpload: cannot resolve %s port %s\n", opt_host, opt_port);
        exit(1);
    }
    sock_t fd = BAD_SOCK;
    for (ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd == BAD_SOCK) continue;
#ifdef _WIN32
        if (connect(fd, ai->ai_addr, (int)ai->ai_addrlen) == 0) break;
#else
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
#endif
        net_close(fd);
        fd = BAD_SOCK;
    }
    freeaddrinfo(res);
    if (fd == BAD_SOCK) {
        fprintf(stderr, "httpload: cannot connect to %s port %s\n", opt_host, opt_port);
        exit(1);
    }
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof one);
    if (!net_nonblock(fd)) fatal("cannot make a socket non-blocking");
    return fd;
}

static void lose(conn_t *c, uint64_t *done, const char *why) {
    /* the request in flight on a dead connection is lost: count it as done (and as an error) */
    n_errors++;
    if (c->state == C_SEND || c->state == C_RECV) (*done)++;
    describe(why, NULL, 0);
    kill_conn(c);
}

/* tries to send the rest of the request; returns 0 when the connection died */
static int pump_send(conn_t *c, uint64_t *done) {
    while (c->sent < req_len) {
        long r = net_send(c->fd, req_text + c->sent, req_len - c->sent);
        if (r == -1) {                    /* the socket is full: wait until it is writable */
            if (!c->want_write) watch_set(c, 1, 0);
            return 1;
        }
        if (r < 0) {
            n_closed++;
            lose(c, done, "send failed (the server closed the connection?)");
            return 0;
        }
        c->sent += (size_t)r;
    }
    if (c->want_write) watch_set(c, 0, 0);
    c->state = C_RECV;
    return 1;
}

static void start_request(conn_t *c, uint64_t *done) {
    c->state = C_SEND;
    c->sent = 0;
    c->len = 0;
    c->scan = 0;
    c->t0 = now_ns();
    pump_send(c, done);
}

/* reads what a readable connection has; on a complete reply, starts its next request */
static void on_readable(conn_t *c, uint64_t *issued, uint64_t *done, uint64_t total, int timed,
                        uint64_t *last_progress) {
    for (;;) {
        if (c->cap - c->len < 4096) {
            size_t ncap = c->cap ? c->cap * 2 : 16384;
            if (ncap > ((size_t)64 << 20)) {
                n_proto++;
                lose(c, done, "reply over 64 MiB");
                return;
            }
            char *nb = realloc(c->buf, ncap);
            if (!nb) fatal("out of memory");
            c->buf = nb;
            c->cap = ncap;
        }
        long r = net_recv(c->fd, c->buf + c->len, c->cap - c->len);
        if (r == -1) return;              /* nothing more for now */
        if (r == 0 || r == -2) {
            n_closed++;
            lose(c, done, r == 0 ? "the server closed the connection" : "recv failed");
            return;
        }
        if (c->state == C_IDLE) {         /* bytes nobody asked for */
            n_proto++;
            lose(c, done, "data on an idle connection");
            return;
        }
        c->len += (size_t)r;
        int pr = parse_reply(c);
        if (pr == R_MORE) continue;
        if (pr == R_FATAL) {
            lose(c, done, "malformed reply");
            return;
        }
        uint64_t t1 = now_ns();          /* R_DONE */
        if (timed) hist_add(t1 - c->t0);
        (*done)++;
        *last_progress = t1;
        if (*issued < total) {
            (*issued)++;
            start_request(c, done);
        } else {
            c->state = C_IDLE;
        }
        return;
    }
}

/* Runs `total` requests over the live connections; times them when `timed`. Returns elapsed ns. */
static uint64_t run_phase(uint64_t total, int timed) {
    uint64_t issued = 0, done = 0;
    size_t *idx = calloc(n_conns > 256 ? n_conns : 256, sizeof *idx);
    short *ev = calloc(n_conns > 256 ? n_conns : 256, sizeof *ev);
    if (!idx || !ev) fatal("out of memory");
    uint64_t t_start = now_ns(), last_progress = t_start;
    for (size_t i = 0; i < n_conns && issued < total; i++) {
        if (conns[i].state == C_DEAD) continue;
        issued++;
        start_request(&conns[i], &done);
    }
    while (done < total) {
        int busy = 0;
        for (size_t i = 0; i < n_conns && !busy; i++)
            busy = conns[i].state == C_SEND || conns[i].state == C_RECV;
        if (!busy) {
            /* every connection died; the rest of the requests can never be sent */
            n_errors += total - done;
            describe("no connection left", NULL, 0);
            break;
        }
        int n = watch_wait(idx, ev, 1000);
        if (n == 0) {
            if (now_ns() - last_progress > (uint64_t)opt_timeout * 1000000000u) {
                n_stalled++;
                n_errors += total - done;
                describe("no reply for --timeout seconds", NULL, 0);
                break;
            }
            continue;
        }
        for (int k = 0; k < n; k++) {
            conn_t *c = &conns[idx[k]];
            short e = ev[k];
            if (c->state == C_DEAD) continue;
            if (c->state == C_SEND) {
                if (e & (POLLERR | POLLNVAL)) {
                    n_closed++;
                    lose(c, &done, "connection error while sending");
                    continue;
                }
                pump_send(c, &done);      /* the reply is read on a later readable event */
                continue;
            }
            /* C_RECV or C_IDLE: read what is there (also on POLLHUP/POLLERR: data may come with them) */
            on_readable(c, &issued, &done, total, timed, &last_progress);
        }
    }
    free(idx);
    free(ev);
    return now_ns() - t_start;
}

int main(int argc, char **argv) {
    parse_args(argc, argv);
    net_init();

    /* the request, built once */
    size_t body_len = opt_body ? strlen(opt_body) : 0;
    size_t cap = strlen(opt_method) + strlen(opt_path) + strlen(opt_host) + strlen(opt_port) +
                 strlen(opt_ctype) + body_len + 200;
    req_text = malloc(cap);
    if (!req_text) return 1;
    int n;
    if (opt_body)
        n = snprintf(req_text, cap,
                     "%s %s HTTP/1.1\r\nHost: %s:%s\r\nConnection: keep-alive\r\n"
                     "Content-Type: %s\r\nContent-Length: %zu\r\n\r\n%s",
                     opt_method, opt_path, opt_host, opt_port, opt_ctype, body_len, opt_body);
    else
        n = snprintf(req_text, cap, "%s %s HTTP/1.1\r\nHost: %s:%s\r\nConnection: keep-alive\r\n\r\n",
                     opt_method, opt_path, opt_host, opt_port);
    if (n < 0 || (size_t)n >= cap) return 1;
    req_len = (size_t)n;

    n_conns = (size_t)opt_conns;
    conns = calloc(n_conns, sizeof *conns);
    if (!conns) return 1;
    watch_init();
    for (size_t i = 0; i < n_conns; i++) {
        conns[i].fd = connect_one();
        conns[i].idx = i;
        conns[i].state = C_IDLE;
        watch_set(&conns[i], 0, 1);
    }

    if (opt_warmup > 0) run_phase((uint64_t)opt_warmup, 0);
    uint64_t ns = 0;
    if (n_errors == 0) ns = run_phase((uint64_t)opt_requests, 1);
    for (size_t i = 0; i < n_conns; i++) kill_conn(&conns[i]);

    double secs = (double)ns / 1e9;
    double rps = secs > 0 ? (double)hist_count / secs : 0.0;
    printf("requests=%llu errors=%llu seconds=%.3f rps=%.0f p50_us=%llu p90_us=%llu p99_us=%llu max_us=%llu\n",
           (unsigned long long)hist_count, (unsigned long long)n_errors, secs, rps,
           (unsigned long long)hist_pct(0.50), (unsigned long long)hist_pct(0.90),
           (unsigned long long)hist_pct(0.99), (unsigned long long)hist_max_us);
    fflush(stdout);
    if (n_errors) {
        fprintf(stderr,
                "httpload: %llu errors (status %llu, body %llu, type %llu, closed %llu, malformed %llu, stalled %llu)\n",
                (unsigned long long)n_errors, (unsigned long long)n_status, (unsigned long long)n_body,
                (unsigned long long)n_type, (unsigned long long)n_closed, (unsigned long long)n_proto,
                (unsigned long long)n_stalled);
        return 1;
    }
    return 0;
}
