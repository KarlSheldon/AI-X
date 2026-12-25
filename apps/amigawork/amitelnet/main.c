/* AmiTelnet 1.0.0 — POSIX MC68060 adaptation for AmigaOS68k.
 * Protocol state machine in telnet.c / telnet.h is retained verbatim from AmigaWork/AmiTelnet. */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "telnet.h"

#define AMI_TELNET_VERSION "1.0.0-amigaos68k"
#define NETWORK_BUFFER_SIZE 4096
#define INPUT_BUFFER_SIZE 512

typedef struct {
    int sock;
    int failed;
} client_context;

static volatile sig_atomic_t g_stop = 0;
static void on_sigint(int s) { (void)s; g_stop = 1; }

static uint32_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

static void usage(FILE *stream) {
    fprintf(stream,
            "Usage: AmiTelnet [-p port] [-e] [--send CMD] [--timeout MS] [telnet://]host[:port]\n"
            "  -p port       TCP port (default: 23)\n"
            "  -e            always echo typed input locally\n"
            "  --send CMD    send initial line after connecting\n"
            "  --timeout MS  auto-exit after MS milliseconds (0 = wait)\n"
            "  --help        show this help\n"
            "  --version     show version\n");
}

static int display_sink(const unsigned char *data, size_t length, void *context) {
    client_context *c = (client_context *)context;
    if (length == 0) return 0;
    size_t w = fwrite(data, 1, length, stdout);
    fflush(stdout);
    if (w != length) { c->failed = 1; return -1; }
    return 0;
}

static int send_all(client_context *c, const unsigned char *data, size_t length) {
    size_t off = 0;
    while (off < length) {
        ssize_t n = send(c->sock, data + off, length - off, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
            c->failed = 1;
            return -1;
        }
        if (n == 0) { c->failed = 1; return -1; }
        off += (size_t)n;
    }
    return 0;
}

static int reply_sink(const unsigned char *data, size_t length, void *context) {
    return send_all((client_context *)context, data, length);
}

static int connect_tcp(const char *host, unsigned short port) {
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%u", (unsigned)port);
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, pstr, &hints, &res) != 0 || !res) return -1;
    int fd = -1;
    for (struct addrinfo *ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

static int parse_telnet_uri(const char *arg, char *host, size_t hcap, unsigned long *port) {
    if (strncasecmp(arg, "telnet://", 9) != 0) return 0;
    const char *p = arg + 9;
    const char *end = p;
    while (*end && *end != '/' && *end != ':') end++;
    size_t hl = (size_t)(end - p);
    if (hl == 0 || hl >= hcap) return 0;
    memcpy(host, p, hl);
    host[hl] = 0;
    if (*end == ':') {
        unsigned long pv = strtoul(end + 1, NULL, 10);
        if (pv >= 1 && pv <= 65535) *port = pv;
    }
    return 1;
}

int main(int argc, char **argv) {
    char host_buf[192] = "";
    unsigned long port = 23;
    int force_echo = 0;
    const char *send_cmd = NULL;
    unsigned long timeout_ms = 0;

    signal(SIGPIPE, SIG_IGN);
    signal(SIGINT, on_sigint);

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("AmiTelnet %s (MC68060, AmigaOS68k)\n", AMI_TELNET_VERSION);
            return 0;
        }
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout);
            return 0;
        }
        if (strcmp(argv[i], "-e") == 0) { force_echo = 1; continue; }
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            char *end = NULL;
            port = strtoul(argv[++i], &end, 10);
            if (!end || *end != '\0' || port == 0 || port > 65535) {
                fprintf(stderr, "AmiTelnet: invalid port '%s'\n", argv[i]);
                return 2;
            }
            continue;
        }
        if (strcmp(argv[i], "--send") == 0 && i + 1 < argc) { send_cmd = argv[++i]; continue; }
        if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc) {
            timeout_ms = strtoul(argv[++i], NULL, 10);
            continue;
        }
        if (argv[i][0] == '-') {
            fprintf(stderr, "AmiTelnet: unknown option '%s'\n", argv[i]);
            return 2;
        }
        if (!parse_telnet_uri(argv[i], host_buf, sizeof(host_buf), &port)) {
            const char *col = strchr(argv[i], ':');
            if (col && col != argv[i]) {
                size_t hl = (size_t)(col - argv[i]);
                if (hl >= sizeof(host_buf)) hl = sizeof(host_buf) - 1;
                memcpy(host_buf, argv[i], hl);
                host_buf[hl] = 0;
                unsigned long pv = strtoul(col + 1, NULL, 10);
                if (pv >= 1 && pv <= 65535) port = pv;
            } else {
                snprintf(host_buf, sizeof(host_buf), "%s", argv[i]);
            }
        }
    }
    if (!host_buf[0]) {
        fprintf(stderr, "AmiTelnet: a host is required.\n");
        usage(stderr);
        return 2;
    }

    int fd = connect_tcp(host_buf, (unsigned short)port);
    if (fd < 0) {
        fprintf(stderr, "AmiTelnet: failed to connect to %s:%lu\n", host_buf, port);
        return 1;
    }

    client_context client = { fd, 0 };
    tn_state telnet;
    tn_init(&telnet, 80, 24);
    printf("AmiTelnet: connected to %s:%lu\n", host_buf, port);
    fflush(stdout);

    int sent_initial = 0;
    uint32_t t0 = now_ms();
    int use_stdin = isatty(STDIN_FILENO);
    unsigned char netbuf[NETWORK_BUFFER_SIZE];

    while (!g_stop && !client.failed) {
        if (send_cmd && !sent_initial && (now_ms() - t0 >= 250U)) {
            unsigned char enc[INPUT_BUFFER_SIZE * 2];
            size_t cl = strlen(send_cmd);
            if (cl > INPUT_BUFFER_SIZE - 2) cl = INPUT_BUFFER_SIZE - 2;
            char line[INPUT_BUFFER_SIZE];
            memcpy(line, send_cmd, cl);
            line[cl++] = '\r';
            size_t el = tn_encode_input((const unsigned char *)line, cl, enc, sizeof(enc));
            if (el > 0) send_all(&client, enc, el);
            sent_initial = 1;
        }
        struct pollfd pfds[2];
        nfds_t nfds = 1;
        pfds[0].fd = fd;
        pfds[0].events = POLLIN;
        if (use_stdin) {
            pfds[1].fd = STDIN_FILENO;
            pfds[1].events = POLLIN;
            nfds = 2;
        }
        int pr = poll(pfds, nfds, 100);
        if (pr > 0 && (pfds[0].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t r = recv(fd, netbuf, sizeof(netbuf), 0);
            if (r == 0) {
                printf("\nAmiTelnet: connection closed by remote host.\n");
                break;
            }
            if (r < 0) {
                if (errno != EINTR && errno != EAGAIN) {
                    fprintf(stderr, "AmiTelnet: recv error: %s\n", strerror(errno));
                    break;
                }
            } else {
                if (tn_receive(&telnet, netbuf, (size_t)r, display_sink, reply_sink, &client) != 0) break;
            }
        }
        if (use_stdin && pr > 0 && (pfds[1].revents & POLLIN)) {
            unsigned char in[INPUT_BUFFER_SIZE], enc[INPUT_BUFFER_SIZE * 2];
            ssize_t n = read(STDIN_FILENO, in, sizeof(in));
            if (n <= 0) break;
            size_t el = tn_encode_input(in, (size_t)n, enc, sizeof(enc));
            if (force_echo || !telnet.remote_echo) display_sink(in, (size_t)n, &client);
            if (el > 0 && send_all(&client, enc, el) != 0) break;
        }
        if (timeout_ms > 0 && (now_ms() - t0) >= timeout_ms) {
            /* Ensure initial send happened even with short timeout */
            if (send_cmd && !sent_initial) {
                unsigned char enc[INPUT_BUFFER_SIZE * 2];
                size_t cl = strlen(send_cmd);
                if (cl > INPUT_BUFFER_SIZE - 2) cl = INPUT_BUFFER_SIZE - 2;
                char line[INPUT_BUFFER_SIZE];
                memcpy(line, send_cmd, cl);
                line[cl++] = '\r';
                size_t el = tn_encode_input((const unsigned char *)line, cl, enc, sizeof(enc));
                if (el > 0) send_all(&client, enc, el);
            }
            break;
        }
    }

    close(fd);
    return client.failed ? 1 : 0;
}
