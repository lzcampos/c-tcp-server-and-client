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
    Simple educational TCP server using only POSIX/Linux sockets.
    - Listens on a TCP port (default 9090)
    - Accepts one client at a time (simple model for learning)
    - Enables TCP keep-alive on accepted connections
    - Reads newline-delimited requests and replies with a sample response
    - Keeps the connection open for multiple requests until the client closes

    Build:  make server
    Run:    ./server [port]
*/

static volatile sig_atomic_t terminationRequested = 0;

static void handle_signal(int signum) {
    (void)signum;
    terminationRequested = 1;
}

/* Convert a sockaddr to a human-readable "ip:port" string. */
static void format_sockaddr(const struct sockaddr_in *addr, char *out, size_t outLen) {
    char ipBuffer[INET_ADDRSTRLEN] = {0};
    const char *ipStr = inet_ntop(AF_INET, &addr->sin_addr, ipBuffer, sizeof(ipBuffer));
    if (ipStr == NULL) {
        snprintf(out, outLen, "unknown:0");
        return;
    }
    unsigned short portHostOrder = ntohs(addr->sin_port);
    snprintf(out, outLen, "%s:%hu", ipStr, portHostOrder);
}

/* Enable TCP keep-alive on a socket, with Linux-specific tuning when available. */
static int enable_tcp_keepalive(int socketFd, int idleSeconds, int intervalSeconds, int maxProbes) {
    int enable = 1;
    if (setsockopt(socketFd, SOL_SOCKET, SO_KEEPALIVE, &enable, sizeof(enable)) < 0) {
        return -1;
    }

#ifdef __linux__
    /* These options are Linux-specific. They control when and how often probes are sent. */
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

/* Create, bind, and listen on a TCP socket. Returns the listening fd or -1 on error. */
static int create_listening_socket(uint16_t port) {
    int listenFd = socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd < 0) {
        perror("socket");
        return -1;
    }

    /* Allow quick restart after server restarts by reusing the address. */
    int reuse = 1;
    if (setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
        perror("setsockopt(SO_REUSEADDR)");
        close(listenFd);
        return -1;
    }

    // Allow multiple connections to the same port
    int reusePort = 1;
    if (setsockopt(listenFd, SOL_SOCKET, SO_REUSEPORT, &reusePort, sizeof(reusePort)) < 0) {
        perror("setsockopt(SO_REUSEPORT)");
        close(listenFd);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(listenFd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(listenFd);
        return -1;
    }
    if (listen(listenFd, 10) < 0) {
        perror("listen");
        close(listenFd);
        return -1;
    }

    return listenFd;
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
            /* EOF */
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

/* Handle a connected client: read lines and reply with a sample response. */
static void handle_client(int clientFd, const struct sockaddr_in *clientAddr) {
    if (enable_tcp_keepalive(clientFd, /*idleSeconds*/ 10, /*intervalSeconds*/ 3, /*maxProbes*/ 5) < 0) {
        perror("setsockopt keep-alive (client)");
        /* Keep going; connection may still work without keep-alive. */
    }

    char clientInfo[64];
    format_sockaddr(clientAddr, clientInfo, sizeof(clientInfo));
    printf("Client connected: %s\n", clientInfo);
    fflush(stdout);

    /* Ignore SIGPIPE so that a send to a closed peer doesn't terminate us. */
    signal(SIGPIPE, SIG_IGN);

    const char *sampleResponse = "SERVER_RESPONSE: Hello from TCP server (connection is kept alive)\n";
    char lineBuffer[1024];

    for (;;) {
        ssize_t r = read_line(clientFd, lineBuffer, sizeof(lineBuffer));
        if (r < 0) {
            perror("recv/read_line");
            break;
        }
        if (r == 0) {
            /* Client closed connection */
            printf("Client %s closed the connection.\n", clientInfo);
            fflush(stdout);
            break;
        }

        /* Demonstrate that we received a request by echoing it to stdout. */
        /* The protocol is trivial: any line triggers the sample response. */
        printf("Received from %s: %s", clientInfo, lineBuffer);
        fflush(stdout);

        if (write_all(clientFd, sampleResponse, strlen(sampleResponse)) < 0) {
            perror("send/write_all");
            break;
        }
    }

    close(clientFd);
    printf("Connection with %s closed.\n", clientInfo);
    fflush(stdout);
}

int main(int argc, char **argv) {
    /* Install a signal handler so Ctrl+C leads to a graceful shutdown. */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    uint16_t port = 9090;
    if (argc >= 2) {
        long val = strtol(argv[1], NULL, 10);
        if (val > 0 && val < 65536) {
            port = (uint16_t)val;
        } else {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
    }

    int listenFd = create_listening_socket(port);
    if (listenFd < 0) {
        return EXIT_FAILURE;
    }

    /* Show where we're listening. */
    printf("Server listening on 0.0.0.0:%u\n", (unsigned)port);
    fflush(stdout);

    *struct clientsMap = {0};

    while (!terminationRequested) {
        struct sockaddr_in clientAddr;
        socklen_t clientLen = (socklen_t)sizeof(clientAddr);
        int clientFd = accept(listenFd, (struct sockaddr *)&clientAddr, &clientLen);
        if (clientFd < 0) {
            if (errno == EINTR) {
                /* Interrupted by a signal; check termination request. */
                continue;
            }
            perror("accept");
            break;
        }

        /* Educational single-connection handling: process synchronously. */
        handle_client(clientFd, &clientAddr);
    }

    close(listenFd);
    printf("Server shutting down.\n");
    fflush(stdout);
    return EXIT_SUCCESS;
}


