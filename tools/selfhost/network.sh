# Git's large links and pack operations need the developer heap. Keep
# this compiler and runtime private to the network build.
set -e
cd /build/sdk/net
cc=/build/sdk/bootstrap/workcc
cp ../lib/libc.a libc.a
$cc -I../bootstrap -I. -DSRVROS_DEVKIT_HEAP -c -o l_posix_alloc.o ../bootstrap/lib/posix_alloc.c
$cc -I../bootstrap -I. -DSRVROS_DEVKIT_STDIO -c -o l_posix_stdio.o ../bootstrap/lib/posix_stdio.c
$cc -I../bootstrap -I../bootstrap/lib -DSRVROS_DEVKIT_NULL_FALLBACK -c -o l_posix_file.o posix_file.c
../ar/ar rcs libc.a l_posix_alloc.o l_posix_stdio.o l_posix_file.o
$cc -I../bootstrap/tinycc -DSRVROS_BIG_HEAP -c -o libtcc.o ../bootstrap/tinycc/libtcc.c
$cc -I../bootstrap/tinycc -c -o driver.o driver.c
cd ../bootstrap/tinycc
$cc -r -o ../../net/parts.o tccpp.o tccgen.o tccelf.o tccrun.o x86_64-gen.o x86_64-link.o i386-asm.o tccasm.o
cd ../../net
$cc -nostdlib -o cc driver.o libtcc.o parts.o ../lib/crt.o libc.a
./cc --version
cd ../system/mbedtls
/fat/bin/sh build.sh
cd ../curl
/fat/bin/sh build.sh
/fat/bin/sh cli.sh onboard
echo SELFHOST_CURL_HTTPS
cd ../git
/fat/bin/sh build.sh
echo SELFHOST_GIT_HTTPS
