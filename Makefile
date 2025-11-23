CC := gcc
CFLAGS := -Wall -Wextra -Wpedantic -O2 -std=c11
LDFLAGS :=

SRV_DIR := server
CLI_DIR := client

SERVERS := server-select server-poll server-epoll
CLIENTS := client multiple-client
ALL := $(SERVERS) $(CLIENTS)

.PHONY: all servers clients clean

all: $(ALL)

servers: $(SERVERS)

clients: $(CLIENTS)

server-select: $(SRV_DIR)/server-multiple-client-with-select.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

server-poll: $(SRV_DIR)/server-multiple-client-with-poll.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

server-epoll: $(SRV_DIR)/server-multiple-client-with-epoll.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

# Optional: single-connection server demo (not built by default)
server-single: $(SRV_DIR)/server-single-client.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

client: $(CLI_DIR)/client.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

multiple-client: $(CLI_DIR)/multiple-clients.c
	$(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)

clean:
	rm -f $(ALL) server-single

