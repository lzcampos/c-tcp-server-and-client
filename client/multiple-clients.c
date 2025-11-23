#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

/*
    Simple educational TCP client using only POSIX/Linux sockets.
    - Connects to a TCP server (default 127.0.0.1:9090)
    - Enables TCP keep-alive on the connection
    - Sends several newline-delimited requests, reading a response for each
    - Keeps the connection open between requests (demonstrates persistent connections)

    Build:  make client
    Run:    ./client [server_ip] [port] [num_requests]
            e.g., ./client 127.0.0.1 9090 3
*/

static volatile sig_atomic_t terminationRequested = 0;

static void handle_signal(int signum) {
    (void)signum;
    terminationRequested = 1;
}

/* Enable TCP keep-alive on a socket, with Linux-specific tuning when available. */
static int enable_tcp_keepalive(int socketFd, int idleSeconds, int intervalSeconds, int maxProbes) {
    int enable = 1;
    if (setsockopt(socketFd, SOL_SOCKET, SO_KEEPALIVE, &enable, sizeof(enable)) < 0) {
        return -1;
    }

#ifdef __linux__
    if (setsockopt(socketFd, IPPROTO_TCP, TCP_KEEPIDLE, &idleSeconds, sizeof(idleSeconds)) < 0) {
        return -1;
    }
    if (setsockopt(socketFd, IPPROTO_TCP, TCP_KEEPINTVL, &intervalSeconds, sizeof(intervalSeconds)) < 0) {
        return -1;
    }
    if (setsockopt(socketFd, IPPROTO_TCP, TCP_KEEPCNT, &maxProbes, sizeof(maxProbes)) < 0) {
        return -1;
    }
#else
    (void)idleSeconds;
    (void)intervalSeconds;
    (void)maxProbes;
#endif

    return 0;
}

/* Write all bytes in 'data' to the socket. Returns 0 on success, -1 on error. */
static int write_all(int socketFd, const char *data, size_t len) {
    size_t totalWritten = 0;
    while (totalWritten < len) {
        ssize_t n = send(socketFd, data + totalWritten, len - totalWritten, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        totalWritten += (size_t)n;
    }
    return 0;
}

/*
    Read a single line (up to and including '\n') from socketFd into buffer.
    - buffer will be null-terminated
    - maxLen includes space for the null terminator
    Returns:
        >0 : number of bytes placed in buffer (excluding null terminator)
         0 : clean EOF
        -1 : error
*/
static ssize_t read_line(int socketFd, char *buffer, size_t maxLen) {
    size_t used = 0;
    while (used + 1 < maxLen) {
        char c;
        ssize_t n = recv(socketFd, &c, 1, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            if (used == 0) {
                return 0;
            }
            break;
        }
        buffer[used++] = c;
        if (c == '\n') {
            break;
        }
    }
    buffer[used] = '\0';
    return (ssize_t)used;
}

int main(int argc, char **argv) {
    /* Install a signal handler so Ctrl+C leads to a graceful shutdown. */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    const char *serverIp = "127.0.0.1";
    uint16_t serverPort = 9090;
    int numRequests = 3;

    if (argc >= 2) {
        serverIp = argv[1];
    }
    if (argc >= 3) {
        long val = strtol(argv[2], NULL, 10);
        if (val > 0 && val < 65536) {
            serverPort = (uint16_t)val;
        } else {
            fprintf(stderr, "Invalid port: %s\n", argv[2]);
            return EXIT_FAILURE;
        }
    }
    if (argc >= 4) {
        long val = strtol(argv[3], NULL, 10);
        if (val > 0 && val < 100000) {
            numRequests = (int)val;
        } else {
            fprintf(stderr, "Invalid num_requests: %s\n", argv[3]);
            return EXIT_FAILURE;
        }
    }

    int numClients = 10;
    if (argc >= 5) {
        long val = strtol(argv[4], NULL, 10);
        if (val > 0 && val < 100000) {
            numClients = (int)val;
        } else {
            fprintf(stderr, "Invalid num_clients: %s\n", argv[4]);
            return EXIT_FAILURE;
        }
    }

    /* Ignore SIGPIPE so that a send to a closed peer doesn't terminate us. */
    signal(SIGPIPE, SIG_IGN);

    struct sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(serverPort);
    if (inet_pton(AF_INET, serverIp, &serverAddr.sin_addr) != 1) {
        fprintf(stderr, "Invalid server IP: %s\n", serverIp);
        return EXIT_FAILURE;
    }

    int sockFds[numClients];
    for (int i = 0; i < numClients; i++) {
        int sockFd = socket(AF_INET, SOCK_STREAM, 0);
        if (sockFd < 0) {
            perror("socket");
            return EXIT_FAILURE;
        }
            /* Enable keep-alive for this connection. */
        if (enable_tcp_keepalive(sockFd, /*idleSeconds*/ 10, /*intervalSeconds*/ 3, /*maxProbes*/ 5) < 0) {
            perror("setsockopt keep-alive (client)");
            /* Keep going anyway. */
        }
        sockFds[i] = sockFd;
    }



    for (int i = 0; i < numClients; i++) {
        if (connect(sockFds[i], (struct sockaddr *)&serverAddr, sizeof(serverAddr)) < 0) {
            perror("connect");
            close(sockFds[i]);
            return EXIT_FAILURE;
        }
        printf("Client %d connected to %s:%u\n", i, serverIp, (unsigned)serverPort);
        fflush(stdout);
    }

    int requestsPerClient[numClients];
    memset(requestsPerClient, 0, sizeof(requestsPerClient));

    for (int i = 0; i < numRequests && !terminationRequested; i++) {
        char recvBuffer[1024];
        for (int j = 0; j <  numClients; j++) {
            char requestLine[256];
            snprintf(requestLine, sizeof(requestLine), "PING %d BY CLIENT %d\n", i + 1, j);

            if (write_all(sockFds[j], requestLine, strlen(requestLine)) < 0) {
                perror("send/write_all");
                break;
            }
            printf("Client %d sent: %s", j, requestLine);
            fflush(stdout);
            requestsPerClient[j]++;

            ssize_t r = read_line(sockFds[j], recvBuffer, sizeof(recvBuffer));
            if (r < 0) {
                perror("recv/read_line");
                break;
            }
            if (r == 0) {
                printf("Server closed the connection.\n");
                fflush(stdout);
                break;
            }
            printf("Client %d received: %s", j, recvBuffer);
            fflush(stdout);
        }
    }
    

    /* Graceful close. */
    for (int i = 0; i < numClients; i++) {
        shutdown(sockFds[i], SHUT_RDWR);
        close(sockFds[i]);
    }
    printf("All clients done.\n");
    fflush(stdout);
    return EXIT_SUCCESS;
}


// IP SERVER + IP CLIENT + PORT SERVER + PORT CLIENT


