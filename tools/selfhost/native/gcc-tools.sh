set -e
cd /build/sdk/bootstrap
cc=/build/sdk/bootstrap/workcc
# ld records the assembly object name as an ELF FILE symbol in the
# installed startup object. Keep per-process temporary names out of it.
$cc -c -o crt0.o crt0.S
$cc -c -o setjmp.o lib/setjmp.S
$cc -c -o signal_info_trampoline.o lib/signal_info_trampoline.S
$cc -r -o ../lib/crt.o crt0.o setjmp.o signal_info_trampoline.o
$cc -r -o crt.o ../lib/crt.o tinycc/va_list.c tinycc/libtcc1.c
cd ../lib
make
echo GCC_LIBRARIES_READY
cd ../ar
$cc -o ar ar.c
$cc -DRANLIB -o ranlib ar.c
cp ar livear
cp ranlib liveranlib
cd ../bootstrap
$cc -DSRVROS_ARCHIVES -c -o live.o tinycc/cc.c
cd tinycc
$cc -DSRVROS_BIG_HEAP -c -o ../live-tcc.o libtcc.c
$cc -r -o ../live-parts.o tccpp.c tccgen.c tccelf.c tccrun.c x86_64-gen.c x86_64-link.c i386-asm.c tccasm.c
cd ..
$cc -o livecc live.o live-tcc.o live-parts.o
./livecc --version
cd ../gmake
/fat/bin/sh build.sh
./gmake --version
cd ../elftools
$cc -o elftools elftools.c
$cc -DHAVE_CONFIG_H -I../nasm -c -o insnsd.o insnsd.c
$cc -DHAVE_NDISASM -DHAVE_CONFIG_H -I../nasm -o objdump elftools.c disasm.c sync.c insnsd.o ../nasm/insnsb.c insnsn.c regs.c regdis.c ../nasm/nasmlib.c
echo GCC_TOOLS_READY
cd ../net
cp $cc cc
chmod +x cc
$cc -I. -DSRVROS_DEVKIT_HEAP -c -o alloc.o ../bootstrap/lib/posix_alloc.c
$cc -I. -DSRVROS_DEVKIT_STDIO -c -o stdio.o ../bootstrap/lib/posix_stdio.c
$cc -I../bootstrap/lib -DSRVROS_DEVKIT_NULL_FALLBACK -c -o file.o posix_file.c
cd ../system/mbedtls
/fat/bin/sh build.sh
cd ../curl
/fat/bin/sh build.sh
/fat/bin/sh cli.sh onboard
echo SELFHOST_CURL_HTTPS
cd ../git
/fat/bin/sh build.sh
echo SELFHOST_GIT_HTTPS
