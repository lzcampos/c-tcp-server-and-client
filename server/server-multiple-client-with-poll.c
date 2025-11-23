#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <poll.h>

#define MAX_CLIENTS 1024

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

    struct pollfd fds[MAX_CLIENTS];
    for (int i = 0; i < MAX_CLIENTS; i++) fds[i].fd = -1;

    fds[0].fd = server_fd;
    fds[0].events = POLLIN;

    printf("poll() server on port 9090\n");

    while (1) {
        int ret = poll(fds, MAX_CLIENTS, -1); // wait indefinitely

        if (ret < 0) {
            perror("poll");
            exit(1);
        }

        // New connection?
        if (fds[0].revents & POLLIN) {
            int client_fd = accept(server_fd, NULL, NULL);
            printf("New client %d\n", client_fd);

            // Find empty slot
            for (int i = 1; i < MAX_CLIENTS; i++) {
                if (fds[i].fd == -1) {
                    fds[i].fd = client_fd;
                    fds[i].events = POLLIN;
                    break;
                }
            }
        }

        // Data from clients
        for (int i = 1; i < MAX_CLIENTS; i++) {
            if (fds[i].fd == -1) continue;

            if (fds[i].revents & POLLIN) {
                char buf[1024];
                int n = read(fds[i].fd, buf, sizeof(buf));

                if (n <= 0) {
                    printf("Client %d disconnected\n", fds[i].fd);
                    close(fds[i].fd);
                    fds[i].fd = -1;
                    continue;
                }

                buf[n] = 0;
                printf("Client %d says: %s\n", fds[i].fd, buf);
                write(fds[i].fd, buf, n); // echo
            }
        }
    }
}
