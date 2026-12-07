/* A normal glibc program (gcc -m32 -static). It asks example.com for its address with a UDP
   DNS query, then opens a TCP connection to port 80, sends a short GET and prints the status line.
   Nothing here is special to Tenketsu except that it has to work on Tenketsu's sockets. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int put_name(unsigned char *q, int o, const char *host) {
    const char *p = host;
    while (*p) {
        const char *d = p;
        while (*d && *d != '.') d++;
        int n = (int)(d - p);
        if (n <= 0 || n > 63 || o + n + 2 > 240) return -1;
        q[o++] = (unsigned char)n;
        for (int i = 0; i < n; i++) q[o++] = (unsigned char)p[i];
        p = *d == '.' ? d + 1 : d;
    }
    q[o++] = 0;
    return o;
}
static int skip_name(const unsigned char *p, int len, int o) {
    int guard = 0;
    while (o < len && guard++ < 40) {
        if ((p[o] & 0xC0) == 0xC0) return o + 2 <= len ? o + 2 : -1;
        if (p[o] == 0) return o + 1;
        int n = p[o];
        if (o + 1 + n > len) return -1;
        o += n + 1;
    }
    return -1;
}
static unsigned parse_a(const unsigned char *p, int len) {
    if (len < 12) return 0;
    int qd = (p[4] << 8) | p[5], an = (p[6] << 8) | p[7], o = 12;
    for (int i = 0; i < qd; i++) {
        o = skip_name(p, len, o);
        if (o < 0 || o + 4 > len) return 0;
        o += 4;
    }
    for (int i = 0; i < an; i++) {
        o = skip_name(p, len, o);
        if (o < 0 || o + 10 > len) return 0;
        int type = (p[o] << 8) | p[o + 1];
        int rd = (p[o + 8] << 8) | p[o + 9];
        o += 10;
        if (o + rd > len) return 0;
        if (type == 1 && rd == 4)
            return ((unsigned)p[o] << 24) | ((unsigned)p[o + 1] << 16) | ((unsigned)p[o + 2] << 8) | p[o + 3];
        o += rd;
    }
    return 0;
}
/* Try for a few seconds. MSG_DONTWAIT means a missing reply cannot sit in the kernel forever. */
static int wait_recv(int fd, void *buf, unsigned cap) {
    for (int i = 0; i < 60; i++) {
        int n = (int)recvfrom(fd, buf, cap, MSG_DONTWAIT, 0, 0);
        if (n > 0) return n;
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 100000000L;
        nanosleep(&ts, 0);
    }
    return -1;
}
static int wait_read(int fd, char *buf, unsigned cap) {
    unsigned got = 0;
    for (int i = 0; i < 80 && got < cap; i++) {
        int n = (int)recvfrom(fd, buf + got, cap - got, MSG_DONTWAIT, 0, 0);
        if (n > 0) {
            got += (unsigned)n;
            buf[got] = 0;
            if (strchr(buf, '\n')) return (int)got;
            continue;
        }
        if (n == 0) break;
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 100000000L;
        nanosleep(&ts, 0);
    }
    return (int)got;
}
static unsigned read_dns(void) {
    char conf[256];
    int fd = open("/etc/resolv.conf", O_RDONLY);
    if (fd < 0) return 0;
    int n = (int)read(fd, conf, sizeof conf - 1);
    close(fd);
    if (n <= 0) return 0;
    conf[n] = 0;
    char *p = strstr(conf, "nameserver");
    if (!p) return 0;
    p += 10;
    while (*p == ' ' || *p == '\t') p++;
    unsigned a = 0, b = 0, c = 0, d = 0;
    if (sscanf(p, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return 0;
    if (a > 255 || b > 255 || c > 255 || d > 255) return 0;
    return (a << 24) | (b << 16) | (c << 8) | d;
}

int main(void) {
    unsigned dns = read_dns();
    if (!dns) dns = (10u << 24) | 2u << 8 | 3u;          /* QEMU's built-in resolver, if resolv.conf was empty */
    printf("SOCK DNS server %u.%u.%u.%u\n", dns >> 24, (dns >> 16) & 255, (dns >> 8) & 255, dns & 255);

    int u = socket(AF_INET, SOCK_DGRAM, 0);
    if (u < 0) { printf("SOCK SOCKET FAIL %d\n", errno); return 1; }
    struct timeval tv;
    tv.tv_sec = 8;
    tv.tv_usec = 0;
    setsockopt(u, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

    unsigned char q[256];
    memset(q, 0, sizeof q);
    q[0] = 0x71; q[1] = 0x6B; q[2] = 0x01; q[5] = 1;
    int ql = put_name(q, 12, "example.com");
    if (ql < 0) { printf("SOCK DNS FAIL\n"); return 1; }
    q[ql++] = 0; q[ql++] = 1; q[ql++] = 0; q[ql++] = 1;

    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(53);
    to.sin_addr.s_addr = htonl(dns);
    if (sendto(u, q, (size_t)ql, 0, (struct sockaddr *)&to, sizeof to) < 0) {
        printf("SOCK SENDTO FAIL %d\n", errno);
        return 1;
    }
    unsigned char ans[512];
    int n = wait_recv(u, ans, sizeof ans);
    close(u);
    if (n <= 0) { printf("SOCK RECVFROM FAIL %d\n", errno); return 1; }
    unsigned ip = parse_a(ans, n);
    if (!ip) { printf("SOCK DNS FAIL\n"); return 1; }
    printf("SOCK DNS %u.%u.%u.%u\n", ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255);

    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { printf("SOCK SOCKET FAIL %d\n", errno); return 1; }
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(80);
    to.sin_addr.s_addr = htonl(ip);
    if (connect(s, (struct sockaddr *)&to, sizeof to) < 0) {
        printf("SOCK CONNECT FAIL %d\n", errno);
        return 1;
    }
    const char *req = "GET / HTTP/1.0\r\nHost: example.com\r\nConnection: close\r\n\r\n";
    if (write(s, req, strlen(req)) < 0) { printf("SOCK SEND FAIL %d\n", errno); close(s); return 1; }
    char buf[2048];
    int got = wait_read(s, buf, sizeof buf - 1);
    close(s);
    if (got <= 0) { printf("SOCK RECV FAIL 0\n"); return 1; }
    for (int i = 0; i < got; i++) if (buf[i] == '\r' || buf[i] == '\n') { buf[i] = 0; break; }
    printf("SOCK HTTP %s\n", buf);
    return 0;
}
