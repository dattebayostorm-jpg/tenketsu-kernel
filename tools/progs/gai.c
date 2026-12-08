/* glibc getaddrinfo for example.com. Static and dynamic builds both use this.
   It must come back with an IPv4 address from DNS, not from a line in /etc/hosts. */
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

int main(void) {
    struct addrinfo hints, *res = 0, *p;
    memset(&hints, 0, sizeof hints);
    hints.ai_socktype = SOCK_STREAM;
    int rc = getaddrinfo("example.com", "80", &hints, &res);
    if (rc || !res) {
        printf("GAI FAIL %d\n", rc);
        return 1;
    }
    for (p = res; p; p = p->ai_next) {
        char buf[64];
        if (p->ai_family != AF_INET) continue;
        struct sockaddr_in *in = (struct sockaddr_in *)p->ai_addr;
        if (!inet_ntop(AF_INET, &in->sin_addr, buf, sizeof buf)) continue;
        printf("GAI-OK %s\n", buf);
        freeaddrinfo(res);
        return 0;
    }
    printf("GAI FAIL no-ipv4\n");
    freeaddrinfo(res);
    return 1;
}
