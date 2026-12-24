CC = /fat/sdk/bootstrap/cc

all: userbuild image

userbuild:
	$(CC) -o builder build.c
	./builder

writer:
	$(CC) -I. -o mkiso mkiso.c

image: writer
	./mkiso
