// traceroute_udp.c (Linux) - UDP probes + raw ICMP receive
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <netinet/udp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

static long tvdiff_us(const struct timeval *a, const struct timeval *b) {
    return (a->tv_sec - b->tv_sec) * 1000000L + (a->tv_usec - b->tv_usec);
}

static int resolve_ipv4(const char *host, struct sockaddr_in *out) {
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    int rc = getaddrinfo(host, NULL, &hints, &res);
    if (rc != 0 || !res) return -1;

    memcpy(out, res->ai_addr, sizeof(struct sockaddr_in));
    freeaddrinfo(res);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <host> [max_hops]\n", argv[0]);
        return 1;
    }
    const char *host = argv[1];
    int max_hops = (argc >= 3) ? atoi(argv[2]) : 30;
    if (max_hops <= 0) max_hops = 30;

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    if (resolve_ipv4(host, &dst) != 0) {
        fprintf(stderr, "resolve failed: %s\n", host);
        return 1;
    }

    char dstip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &dst.sin_addr, dstip, sizeof(dstip));
    printf("traceroute to %s (%s), %d hops max\n", host, dstip, max_hops);

    int sendfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sendfd < 0) { perror("socket UDP"); return 1; }

    int icmpfd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (icmpfd < 0) { perror("socket RAW ICMP (need sudo/CAP_NET_RAW)"); return 1; }

    const int base_port = 33434;
    const int probes_per_hop = 3;

    for (int ttl = 1; ttl <= max_hops; ttl++) {
        if (setsockopt(sendfd, IPPROTO_IP, IP_TTL, &ttl, sizeof(ttl)) < 0) {
            perror("setsockopt(IP_TTL)");
            break;
        }

        printf("%2d  ", ttl);
        fflush(stdout);

        int got_any = 0;
        char hop_ip[INET_ADDRSTRLEN] = {0};

        for (int p = 0; p < probes_per_hop; p++) {
            int dport = base_port + (ttl - 1) * probes_per_hop + p;
            dst.sin_port = htons((uint16_t)dport);

            char payload[] = "ouo-trace";
            struct timeval t0, t1;
            gettimeofday(&t0, NULL);

            ssize_t sent = sendto(sendfd, payload, sizeof(payload), 0,
                                  (struct sockaddr *)&dst, sizeof(dst));
            if (sent < 0) {
                printf("!send ");
                continue;
            }

            // wait ICMP reply
            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(icmpfd, &rfds);
            struct timeval tv;
            tv.tv_sec = 2;
            tv.tv_usec = 0;

            int rc = select(icmpfd + 1, &rfds, NULL, NULL, &tv);
            if (rc <= 0) {
                printf("* ");
                continue;
            }

            unsigned char buf[2048];
            struct sockaddr_in from;
            socklen_t fromlen = sizeof(from);
            ssize_t n = recvfrom(icmpfd, buf, sizeof(buf), 0,
                                 (struct sockaddr *)&from, &fromlen);
            if (n < 0) {
                printf("* ");
                continue;
            }

            gettimeofday(&t1, NULL);

            // Outer IP header
            struct ip *oip = (struct ip *)buf;
            int oiphl = oip->ip_hl * 4;
            if (n < oiphl + 8) {
                printf("* ");
                continue;
            }

            struct icmp *ic = (struct icmp *)(buf + oiphl);

            // ICMP payload contains the original IP header + first 8 bytes of transport header (UDP)
            unsigned char *inner = buf + oiphl + 8;
            ssize_t inner_len = n - oiphl - 8;
            if (inner_len < (ssize_t)sizeof(struct ip)) {
                printf("* ");
                continue;
            }

            struct ip *iip = (struct ip *)inner;
            int iiphl = iip->ip_hl * 4;
            if (inner_len < iiphl + (ssize_t)sizeof(struct udphdr)) {
                printf("* ");
                continue;
            }

            struct udphdr *iudp = (struct udphdr *)(inner + iiphl);
            int recv_dport = ntohs(iudp->uh_dport);

            if (recv_dport != dport) {
                // not our probe (could be other traffic)
                printf("* ");
                continue;
            }

            char rip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &from.sin_addr, rip, sizeof(rip));
            if (!got_any) {
                strncpy(hop_ip, rip, sizeof(hop_ip) - 1);
                printf("%s  ", hop_ip);
                got_any = 1;
            }

            double rtt_ms = tvdiff_us(&t1, &t0) / 1000.0;
            printf("%.3f ms ", rtt_ms);

            // If destination reached: ICMP destination unreachable (port unreachable)
            if (ic->icmp_type == ICMP_UNREACH && ic->icmp_code == ICMP_UNREACH_PORT) {
                printf("\n");
                close(sendfd);
                close(icmpfd);
                return 0;
            }
        }

        if (!got_any) printf("???");
        printf("\n");
    }

    close(sendfd);
    close(icmpfd);
    return 0;
}
