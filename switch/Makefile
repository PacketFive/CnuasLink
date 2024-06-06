CC      ?= gcc
CFLAGS  ?= -O2 -g -Wall -Wextra -std=gnu11 \
           -Iinclude -Isrc

SRCS := src/cnuaslink_switch.c src/cnuaslink_loop.c src/cnuaslink_mgmt.c src/main.c
OBJS := $(SRCS:.c=.o)

PREFIX  ?= /usr/local
BINDIR  ?= $(PREFIX)/sbin

BIN := cnuasgpu-link-switchd

all: $(BIN)

$(BIN): $(OBJS)
	$(CC) -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c -o $@ $<

install: $(BIN)
	install -d $(DESTDIR)$(BINDIR)
	install -m 0755 $(BIN) $(DESTDIR)$(BINDIR)/

clean:
	rm -f $(OBJS) $(BIN)

.PHONY: all install clean
