#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <arpa/inet.h>

#define MAX_CLIENTS  FD_SETSIZE   // usually 1024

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
    listen(server_fd, 32);

    int clients[MAX_CLIENTS];
    memset(clients, -1, sizeof(clients));

    fd_set read_fds;

    printf("Server listening on ip %s port %d...\n", inet_ntoa(addr.sin_addr), ntohs(addr.sin_port));
    fflush(stdout);

    while (1) {
        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);

        int maxfd = server_fd;

        // add all clients to the fd_set
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clients[i] >= 0) {
                FD_SET(clients[i], &read_fds);
                if (clients[i] > maxfd) maxfd = clients[i];
            }
        }

        // wait for activity
        select(maxfd + 1, &read_fds, NULL, NULL, NULL);

        // new connection?
        if (FD_ISSET(server_fd, &read_fds)) {
            int client_fd = accept(server_fd, NULL, NULL);
            printf("New client %d\n", client_fd);

            // store it
            for (int i = 0; i < MAX_CLIENTS; i++) {
                if (clients[i] < 0) {
                    clients[i] = client_fd;
                    break;
                }
            }
        }

        // handle data from clients
        for (int i = 0; i < MAX_CLIENTS; i++) {
            int fd = clients[i];
            if (fd >= 0 && FD_ISSET(fd, &read_fds)) {
                char buffer[1024];
                int n = read(fd, buffer, sizeof(buffer));

                if (n <= 0) {
                    // client disconnected
                    printf("Client %d disconnected\n", fd);
                    close(fd);
                    clients[i] = -1;
                } else {
                    buffer[n] = '\0';
                    printf("Received: %s\n", buffer);

                    // Echo back
                    write(fd, buffer, strlen(buffer));
                }
            }
        }
    }
}