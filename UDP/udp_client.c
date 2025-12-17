// udp_client.c
#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <server_ip> <port>\n", argv[0]);
        return 1;
    }
    const char *server_ip = argv[1];
    int port = atoi(argv[2]);

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) { perror("socket"); return 1; }

    struct sockaddr_in srv;
    memset(&srv, 0, sizeof(srv));
    srv.sin_family = AF_INET;
    srv.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, server_ip, &srv.sin_addr) != 1) {
        fprintf(stderr, "inet_pton failed\n");
        close(fd);
        return 1;
    }

    char line[1024];
    printf("Type message, Ctrl+D to quit.\n");
    while (fgets(line, sizeof(line), stdin)) {
        size_t len = strlen(line);

        if (sendto(fd, line, len, 0, (struct sockaddr *)&srv, sizeof(srv)) < 0) {
            perror("sendto");
            continue;
        }

        char buf[2048];
        struct sockaddr_in from;
        socklen_t fromlen = sizeof(from);
        ssize_t n = recvfrom(fd, buf, sizeof(buf) - 1, 0,
                             (struct sockaddr *)&from, &fromlen);
        if (n < 0) { perror("recvfrom"); continue; }
        buf[n] = '\0';
        printf("echo: %s", buf);
    }

    close(fd);
    return 0;
}
