CC ?= gcc
CFLAGS ?= -Wall -Wextra -O2 -std=c11

all: asmedctl

asmedctl: asmedctl.c ../driver/asmed.h
	$(CC) $(CFLAGS) -o $@ asmedctl.c

clean:
	rm -f asmedctl
