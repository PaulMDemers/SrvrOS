set -e
export PATH=/fat/bin:/
cd /devkit/sdk
chmod 755 gcc/cc1
chmod 755 bin/gas
chmod 755 bin/gld
cc -o bin/gcc driver.c
./bin/gcc -fuse-ld=bfd -shared -o gnu-add.so test_dlfcn_module.c
./bin/gcc -fuse-ld=bfd -fPIC -c -o gnu-client.o test_dlfcn_client.c
./bin/gcc -fuse-ld=bfd -shared -o gnu-client.so gnu-client.o gnu-add.so
./bin/gcc -fuse-ld=bfd -shared -o gnu-plugin.so gnu-client.o
cc -o gnu-test test_dlfcn_guest.c
./gnu-test /devkit/sdk/gnu-add.so /devkit/sdk/gnu-client.so /devkit/sdk/gnu-plugin.so
