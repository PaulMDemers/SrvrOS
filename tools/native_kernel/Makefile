# Run from /fat/sdk/kernel after building /fat/sdk/bootstrap/cc.
CC = /fat/sdk/bootstrap/cc
all: builder
	./kbuild

builder:
	$(CC) -o kbuild kbuild.c

link: builder
	./kbuild link
