#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/epoll.h>
#include <arpa/inet.h>

#define MAX_EVENTS 1024

int main() {
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);

    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port   = htons(9090),
        .sin_addr   = { htonl(INADDR_ANY) }
    };

    bind(server_fd, (struct sockaddr*)&addr, sizeof(addr));
    listen(server_fd, 64);

    int ep = epoll_create1(0);

    struct epoll_event ev = {
        .events = EPOLLIN,
        .data.fd = server_fd
    };
    epoll_ctl(ep, EPOLL_CTL_ADD, server_fd, &ev);

    struct epoll_event events[MAX_EVENTS];

    printf("epoll() server running on port 9090\n");

    while (1) {
        int n = epoll_wait(ep, events, MAX_EVENTS, -1);

        for (int i = 0; i < n; i++) {

            // New connection?
            if (events[i].data.fd == server_fd) {
                int client_fd = accept(server_fd, NULL, NULL);
                printf("New client %d\n", client_fd);

                struct epoll_event cev = {
                    .events = EPOLLIN,
                    .data.fd = client_fd
                };
                epoll_ctl(ep, EPOLL_CTL_ADD, client_fd, &cev);
                continue;
            }

            // Client data
            int fd = events[i].data.fd;

            if (events[i].events & EPOLLIN) {
                char buf[1024];
                int r = read(fd, buf, sizeof(buf));

                if (r <= 0) {
                    printf("Client %d disconnected\n", fd);
                    close(fd);
                    epoll_ctl(ep, EPOLL_CTL_DEL, fd, NULL);
                } else {
                    buf[r] = 0;
                    printf("Client %d: %s\n", fd, buf);
                    write(fd, buf, r); // echo
                }
            }
        }
    }
}