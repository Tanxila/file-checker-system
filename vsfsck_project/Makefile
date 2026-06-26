CC = gcc
CFLAGS = -Wall -Wextra -g

all: vsfsck create_fs_image

vsfsck: vsfsck.c
	$(CC) $(CCFLAGS) -o vsfsck vsfsck.c

create_fs_image: create_fs_image.c
	$(CC) $(CCFLAGS) -o create_fs_image create_fs_image.c

clean:
	rm	-f vsfsck create_fs_image fs_image.bin

.PHONY: all clean