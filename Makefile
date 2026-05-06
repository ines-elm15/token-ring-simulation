CC = gcc
CFLAGS = -Wall -Wextra -I./include
BINDIR = bin

all: $(BINDIR)/driver $(BINDIR)/comm

$(BINDIR)/driver: src/driver.c src/message.c
	$(CC) $(CFLAGS) -o $@ $^

$(BINDIR)/comm: src/comm.c src/message.c
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f $(BINDIR)/*