// tcp_client.c
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char *argv[]) {
    if (argc != 3) {
        fprintf(stderr, "Usage: %s <server_ip> <port>\n", argv[0]);
        return 1;
    }
    const char *server_ip = argv[1];
    int port = atoi(argv[2]);

    // 1) socket(AF_INET, SOCK_STREAM, 0) 创建套接字
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return 1; }

    // 2) connect() 发起三次握手
    struct sockaddr_in srv;
    memset(&srv, 0, sizeof(srv));
    srv.sin_family = AF_INET;
    srv.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, server_ip, &srv.sin_addr) != 1) {
        fprintf(stderr, "inet_pton failed\n");
        close(fd);
        return 1;
    }

    if (connect(fd, (struct sockaddr *)&srv, sizeof(srv)) < 0) {
        perror("connect");
        close(fd);
        return 1;
    }

    printf("Connected to %s:%d\n", server_ip, port);

    // 3) 使用 send() 和 recv() 通信
    char line[1024];
    while (fgets(line, sizeof(line), stdin)) {
        size_t len = strlen(line);

        if (send(fd, line, len, 0) < 0) {
            perror("send");
            break;
        }

        char buf[1024];
        ssize_t n = recv(fd, buf, sizeof(buf) - 1, 0);
        if (n == 0) {
            printf("Server closed.\n");
            break;
        }
        if (n < 0) {
            perror("recv");
            break;
        }
        buf[n] = '\0';
        printf("echo: %s", buf);
    }

    close(fd);
    return 0;
}
