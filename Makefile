CC      ?= gcc
CFLAGS  ?= -std=c11 -O2 -g -Wall -Wextra -Wpedantic

SRCS = sfs.c ramdisk.c test_sfs.c

test_sfs: $(SRCS) sfs.h blockdev.h
	$(CC) $(CFLAGS) -o $@ $(SRCS)

test: test_sfs
	./test_sfs

asan: $(SRCS) sfs.h blockdev.h
	$(CC) $(CFLAGS) -fsanitize=address,undefined -o test_sfs_asan $(SRCS)
	./test_sfs_asan

clean:
	rm -f test_sfs test_sfs_asan

.PHONY: test asan clean
