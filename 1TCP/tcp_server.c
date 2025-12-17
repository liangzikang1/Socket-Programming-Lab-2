// tcp_server.c
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <port>\n", argv[0]);
        return 1;
    }
    int port = atoi(argv[1]);

    // 1) socket() 创建监听套接字
    int listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) { perror("socket"); return 1; }

    // 让端口可快速复用（避免 TIME_WAIT 导致 bind 失败）
    int opt = 1;
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    // 2) bind() 绑定端口
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)port);

    if (bind(listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(listen_fd);
        return 1;
    }

    // 3) listen() 进入监听状态
    if (listen(listen_fd, 16) < 0) {
        perror("listen");
        close(listen_fd);
        return 1;
    }

    printf("TCP server listening on port %d...\n", port);

    // 4) accept() 等待客户端连接
    struct sockaddr_in cli;
    socklen_t clilen = sizeof(cli);
    int conn_fd = accept(listen_fd, (struct sockaddr *)&cli, &clilen);
    if (conn_fd < 0) {
        perror("accept");
        close(listen_fd);
        return 1;
    }

    char ip[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &cli.sin_addr, ip, sizeof(ip));
    printf("Client connected: %s:%d\n", ip, ntohs(cli.sin_port));

    // 5) 收发数据：recv()/send()
    char buf[1024];
    while (1) {
        ssize_t n = recv(conn_fd, buf, sizeof(buf) - 1, 0);
        if (n == 0) { // 对端正常关闭
            printf("Client closed.\n");
            break;
        }
        if (n < 0) {
            perror("recv");
            break;
        }
        buf[n] = '\0';
        printf("recv: %s\n", buf);

        // 回显
        ssize_t m = send(conn_fd, buf, n, 0);
        if (m < 0) {
            perror("send");
            break;
        }
    }

    close(conn_fd);
    close(listen_fd);
    return 0;
}
