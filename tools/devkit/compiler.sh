set -e
cd /devkit/sdk/lib
cp /fat/sdk/lib/crt.o crt.o
cp /fat/sdk/lib/libsrvrui.a libsrvrui.a
cp /fat/sdk/lib/libc.a libc.a
/fat/bin/cc -I../include -I. -DSRVROS_DEVKIT_HEAP -c -o l_posix_alloc.o posix_alloc.c
/fat/bin/cc -I../include -I. -DSRVROS_DEVKIT_NULL_FALLBACK -c -o l_posix_file.o posix_file.c
/fat/bin/cc -I../include -I. -DSRVROS_DEVKIT_STDIO -c -o l_posix_stdio.o posix_stdio.c
/fat/bin/cc -I../include -I. -c -o l_posix_math.o posix_math.c
/fat/bin/cc -I../include -I. -c -o l_posix_wchar.o posix_wchar.c
/fat/bin/cc -I../include -I. -c -o l_posix_string.o posix_string.c
/fat/bin/ar rcs libc.a l_posix_alloc.o l_posix_file.o l_posix_stdio.o l_posix_math.o l_posix_wchar.o l_posix_string.o
cd /devkit/sdk/compiler
/fat/bin/cc -I../include -DSRVROS_BIG_HEAP -c -o libtcc.o libtcc.c
/fat/bin/cc -I../include -r -o frontend.o tccpp.c tccgen.c
/fat/bin/cc -I../include -r -o elf.o tccelf.c tccrun.c
/fat/bin/cc -I../include -r -o backend.o x86_64-gen.c x86_64-link.c
/fat/bin/cc -I../include -r -o asm.o i386-asm.c tccasm.c
/fat/bin/cc -I../include -c -o driver.o driver.c
/fat/bin/cc -nostdlib -o ../bin/cc driver.o libtcc.o frontend.o elf.o backend.o asm.o ../lib/crt.o ../lib/libc.a
../bin/cc --version
../bin/cc -o test_case test_case.c
./test_case
echo DEVKIT_CC_OK
