set -e
cd /devkit/sdk/binutils
./gas --64 -o module.o test_dlfcn_module.s
./gld -shared --hash-style=sysv -z max-page-size=4096 -o add.so module.o
/fat/bin/cc -o dltest test_dlfcn_guest.c
./dltest /devkit/sdk/binutils/add.so
echo GNU_MODULE_OK
