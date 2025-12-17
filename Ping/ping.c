// ping.c (Linux) - requires CAP_NET_RAW (sudo or setcap)
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/ip.h>
#include <netinet/ip_icmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

static unsigned short csum(const void *buf, int len) {
    unsigned long sum = 0;
    const unsigned short *p = (const unsigned short *)buf;
    while (len > 1) { sum += *p++; len -= 2; }
    if (len == 1) { sum += *(const unsigned char *)p; }
    sum = (sum >> 16) + (sum & 0xffff);
    sum += (sum >> 16);
    return (unsigned short)(~sum);
}

static long tvdiff_us(const struct timeval *a, const struct timeval *b) {
    // a - b in microseconds
    return (a->tv_sec - b->tv_sec) * 1000000L + (a->tv_usec - b->tv_usec);
}

int main(int argc, char **argv) {
    int count = 4;
    double interval = 1.0;      // seconds
    int payload_size = 56;      // bytes, like classic ping
    int opt;

    while ((opt = getopt(argc, argv, "c:i:s:")) != -1) {
        switch (opt) {
            case 'c': count = atoi(optarg); break;
            case 'i': interval = atof(optarg); break;
            case 's': payload_size = atoi(optarg); break;
            default:
                fprintf(stderr, "Usage: %s [-c count] [-i interval] [-s size] <ip>\n", argv[0]);
                return 1;
        }
    }
    if (optind >= argc) {
        fprintf(stderr, "Usage: %s [-c count] [-i interval] [-s size] <ip>\n", argv[0]);
        return 1;
    }
    const char *dst_ip = argv[optind];

    // Safety guard (diagnostic, not abusive)
    if (interval < 0.2) interval = 0.2;          // minimum 200ms
    if (count <= 0) count = 1;
    if (payload_size < 0) payload_size = 0;
    if (payload_size > 1400) payload_size = 1400; // avoid fragmentation in typical MTU

    int fd = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    if (fd < 0) { perror("socket(AF_INET,SOCK_RAW,IPPROTO_ICMP)"); return 1; }

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    if (inet_pton(AF_INET, dst_ip, &dst.sin_addr) != 1) {
        fprintf(stderr, "inet_pton failed for %s\n", dst_ip);
        close(fd);
        return 1;
    }

    unsigned short ident = (unsigned short)(getpid() & 0xFFFF);

    for (int seq = 1; seq <= count; seq++) {
        unsigned char packet[1500];
        memset(packet, 0, sizeof(packet));

        struct icmp *ic = (struct icmp *)packet;
        ic->icmp_type = ICMP_ECHO;
        ic->icmp_code = 0;
        ic->icmp_id = htons(ident);
        ic->icmp_seq = htons((unsigned short)seq);

        // put send timestamp in payload
        struct timeval tsend;
        gettimeofday(&tsend, NULL);
        int hdrlen = (int)sizeof(struct icmp);
        memcpy(packet + hdrlen, &tsend, sizeof(tsend));

        int plen = payload_size;
        if (plen < (int)sizeof(tsend)) plen = (int)sizeof(tsend);
        int pktlen = hdrlen + plen;

        ic->icmp_cksum = 0;
        ic->icmp_cksum = csum(packet, pktlen);

        ssize_t sent = sendto(fd, packet, pktlen, 0, (struct sockaddr *)&dst, sizeof(dst));
        if (sent < 0) {
            perror("sendto");
            usleep((useconds_t)(interval * 1000000));
            continue;
        }

        // wait reply with timeout (loop to handle other packets)
        struct timeval start_wait, now;
        gettimeofday(&start_wait, NULL);
        
        while (1) {
            gettimeofday(&now, NULL);
            long elapsed_us = tvdiff_us(&now, &start_wait); // result in us
            long timeout_us = 1000000; // 1 second
            long remain_us = timeout_us - elapsed_us;
            
            if (remain_us <= 0) {
                printf("seq=%d timeout\n", seq);
                break;
            }

            struct timeval tv;
            tv.tv_sec = remain_us / 1000000;
            tv.tv_usec = remain_us % 1000000;

            fd_set rfds;
            FD_ZERO(&rfds);
            FD_SET(fd, &rfds);

            int rc = select(fd + 1, &rfds, NULL, NULL, &tv);
            if (rc < 0) {
                perror("select");
                break;
            }
            if (rc == 0) {
                printf("seq=%d timeout\n", seq);
                break;
            }

            unsigned char recvbuf[2000];
            struct sockaddr_in from;
            socklen_t fromlen = sizeof(from);
            ssize_t n = recvfrom(fd, recvbuf, sizeof(recvbuf), 0, (struct sockaddr *)&from, &fromlen);
            if (n < 0) {
                perror("recvfrom");
                continue;
            }

            struct ip *iph = (struct ip *)recvbuf;
            int iphl = iph->ip_hl * 4;
            if (n < iphl + (ssize_t)sizeof(struct icmp)) {
                // Too short
                continue;
            }

            struct icmp *ric = (struct icmp *)(recvbuf + iphl);
            
            // Debug print to see what we are getting
            // fprintf(stderr, "Debug: got type=%d id=%d seq=%d\n", ric->icmp_type, ntohs(ric->icmp_id), ntohs(ric->icmp_seq));

            if (ric->icmp_type == ICMP_ECHOREPLY &&
                ntohs(ric->icmp_id) == ident &&
                ntohs(ric->icmp_seq) == (unsigned short)seq) {

                struct timeval trecv;
                gettimeofday(&trecv, NULL);

                struct timeval ts;
                memcpy(&ts, recvbuf + iphl + (int)sizeof(struct icmp), sizeof(ts));
                long rtt_us = tvdiff_us(&trecv, &ts);

                char rip[INET_ADDRSTRLEN];
                inet_ntop(AF_INET, &from.sin_addr, rip, sizeof(rip));
                printf("%ld bytes from %s: icmp_seq=%d ttl=%d time=%.3f ms\n",
                       (long)(n - iphl), rip, seq, iph->ip_ttl, rtt_us / 1000.0);
                break; // success, break inner while
            } else {
                 // Not our packet, or not a reply (maybe our own echo request looped back)
                 // fprintf(stderr, "Debug: ignored packet type=%d\n", ric->icmp_type);
            }
        }

        usleep((useconds_t)(interval * 1000000));
    }

    close(fd);
    return 0;
}
