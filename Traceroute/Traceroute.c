// Traceroute.c
// UDP probes + raw ICMP receive (macOS/Linux-friendly)
//
// Build: gcc -O2 -Wall Traceroute.c -o Traceroute
// Run  : sudo ./Traceroute -n 8.8.8.8
//        sudo ./Traceroute [-n] [-m max_hops] [-q probes] [-w wait_sec] [-p base_port] host

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/ip.h>        // struct ip
#include <netinet/ip_icmp.h>   // struct icmp
#include <netinet/udp.h>       // struct udphdr
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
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

static void print_host(const struct sockaddr_in *addr, int numeric_only) {
    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip));

    if (numeric_only) {
        printf("%s", ip);
        return;
    }

    char host[NI_MAXHOST];
    int rc = getnameinfo((const struct sockaddr *)addr, sizeof(*addr),
                         host, sizeof(host), NULL, 0, NI_NAMEREQD);
    if (rc == 0) printf("%s (%s)", host, ip);
    else printf("%s", ip);
}

// 判断 buf 开头是否“像 IPv4 头”，像则返回外层 IP 头长度，否则返回 0（表示无外层 IP 头）
static int outer_ip_header_len(const unsigned char *buf, ssize_t n) {
    if (n < (ssize_t)sizeof(struct ip)) return 0;
    const struct ip *ip = (const struct ip *)buf;

    // ip_v / ip_hl 是位域；macOS/Linux 下都可用
    if (ip->ip_v != 4) return 0;
    if (ip->ip_hl < 5) return 0;

    int hlen = ip->ip_hl * 4;
    if (n < hlen) return 0;
    return hlen;
}

int main(int argc, char **argv) {
    int numeric_only = 0;
    int max_hops = 30;
    int probes_per_hop = 3;
    int wait_sec = 2;
    int base_port = 33434;

    int opt;
    while ((opt = getopt(argc, argv, "nm:q:w:p:")) != -1) {
        switch (opt) {
            case 'n': numeric_only = 1; break;
            case 'm': max_hops = atoi(optarg); break;
            case 'q': probes_per_hop = atoi(optarg); break;
            case 'w': wait_sec = atoi(optarg); break;
            case 'p': base_port = atoi(optarg); break;
            default:
                fprintf(stderr,
                        "Usage: %s [-n] [-m max_hops] [-q probes] [-w wait_sec] [-p base_port] <host>\n",
                        argv[0]);
                return 1;
        }
    }

    if (optind >= argc) {
        fprintf(stderr,
                "Usage: %s [-n] [-m max_hops] [-q probes] [-w wait_sec] [-p base_port] <host>\n",
                argv[0]);
        return 1;
    }

    if (max_hops <= 0) max_hops = 30;
    if (probes_per_hop <= 0) probes_per_hop = 3;
    if (wait_sec <= 0) wait_sec = 2;
    if (base_port <= 0) base_port = 33434;

    const char *target = argv[optind];

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    if (resolve_ipv4(target, &dst) != 0) {
        fprintf(stderr, "resolve failed: %s\n", target);
        return 1;
    }

    char dstip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &dst.sin_addr, dstip, sizeof(dstip));
    printf("traceroute to %s (%s), %d hops max, UDP base port %d\n",
           target, dstip, max_hops, base_port);

    // UDP 发送 socket
    int sendfd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sendfd < 0) {
        perror("socket UDP");
        return 1;
    }

    // Raw ICMP 接收 socket（需要 sudo 或 CAP_NET_RAW）
    int icmpfd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (icmpfd < 0) {
        perror("socket RAW ICMP (need sudo or CAP_NET_RAW)");
        close(sendfd);
        return 1;
    }

    const char payload[] = "trace-probe";

    for (int ttl = 1; ttl <= max_hops; ttl++) {
        if (setsockopt(sendfd, IPPROTO_IP, IP_TTL, &ttl, sizeof(ttl)) < 0) {
            perror("setsockopt(IP_TTL)");
            break;
        }

        printf("%2d  ", ttl);
        fflush(stdout);

        int reached = 0;
        int printed_any = 0;
        struct sockaddr_in first_hop_addr;
        memset(&first_hop_addr, 0, sizeof(first_hop_addr));

        for (int p = 0; p < probes_per_hop; p++) {
            int dport = base_port + (ttl - 1) * probes_per_hop + p;
            dst.sin_port = htons((uint16_t)dport);

            struct timeval t0, t1;
            gettimeofday(&t0, NULL);

            if (sendto(sendfd, payload, sizeof(payload), 0,
                       (struct sockaddr *)&dst, sizeof(dst)) < 0) {
                printf("!send ");
                continue;
            }

            // 等待直到超时：期间可能收到无关 ICMP，继续等
            struct timeval start_wait, now;
            gettimeofday(&start_wait, NULL);
            int got_reply = 0;

            while (1) {
                gettimeofday(&now, NULL);
                long elapsed_us = tvdiff_us(&now, &start_wait);
                long timeout_us = (long)wait_sec * 1000000L;
                long remain_us = timeout_us - elapsed_us;
                if (remain_us <= 0) break;

                struct timeval tv;
                tv.tv_sec = remain_us / 1000000L;
                tv.tv_usec = remain_us % 1000000L;

                fd_set rfds;
                FD_ZERO(&rfds);
                FD_SET(icmpfd, &rfds);

                int rc = select(icmpfd + 1, &rfds, NULL, NULL, &tv);
                if (rc <= 0) break;

                unsigned char buf[4096];
                struct sockaddr_in from;
                socklen_t fromlen = sizeof(from);
                ssize_t n = recvfrom(icmpfd, buf, sizeof(buf), 0,
                                     (struct sockaddr *)&from, &fromlen);
                if (n < 0) continue;

                // 外层 IP 头可能不存在
                int oiphl = outer_ip_header_len(buf, n);
                int icmp_off = oiphl;

                // ICMP header 固定 8 字节
                if (n < icmp_off + 8) continue;

                struct icmp *ic = (struct icmp *)(buf + icmp_off);

                // 只关心 traceroute 相关 ICMP
                if (!(ic->icmp_type == ICMP_TIMXCEED || ic->icmp_type == ICMP_UNREACH)) {
                    continue;
                }

                // ICMP 后面引用的"原始 IP 头 + 原始 UDP 头(8字节)"
                unsigned char *inner = buf + icmp_off + 8;
                ssize_t inner_len = n - icmp_off - 8;

                if (inner_len < (ssize_t)sizeof(struct ip)) continue;

                struct ip *iip = (struct ip *)inner;

                if (iip->ip_v != 4 || iip->ip_hl < 5) continue;

                int iiphl = iip->ip_hl * 4;
                if (inner_len < iiphl + (ssize_t)sizeof(struct udphdr)) continue;

                if (iip->ip_p != IPPROTO_UDP) continue;

                struct udphdr *iudp = (struct udphdr *)(inner + iiphl);
                int recv_dport = ntohs(iudp->uh_dport);

                // 用目的端口匹配：只处理本次 probe
                if (recv_dport != dport) continue;

                // 匹配成功：记录 RTT 并打印
                gettimeofday(&t1, NULL);
                got_reply = 1;

                if (!printed_any) {
                    first_hop_addr = from;
                    print_host(&from, numeric_only);
                    printf("  ");
                    printed_any = 1;
                } else if (from.sin_addr.s_addr != first_hop_addr.sin_addr.s_addr) {
                    // 该 hop 不同路由器回包（可能发生），附加打印
                    printf("  ");
                    print_host(&from, 1);
                    printf(" ");
                }

                double rtt_ms = tvdiff_us(&t1, &t0) / 1000.0;
                printf("%.3f ms ", rtt_ms);

                if (ic->icmp_type == ICMP_UNREACH && ic->icmp_code == ICMP_UNREACH_PORT) {
                    reached = 1;
                }
                break; // 当前 probe 已拿到匹配回包
            }

            if (!got_reply) {
                printf("* ");
            }
        }

        printf("\n");
        if (reached) break;
    }

    close(sendfd);
    close(icmpfd);
    return 0;
}
