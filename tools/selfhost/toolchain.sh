set -e
cd /build/sdk/bootstrap
make
# The transition CD can predate code generator and header changes. Build
# a temporary compiler against the staged SDK, then use it to recompile
# everything that enters the live compiler and startup object.
mkdir -p stage1
./cc -c -o stage1/workcc.o workcc.c
./cc -nostdlib -o stage1/cc stage1/workcc.o libtcc.o runtime.o
export CC_PREFIX=stage1/
make
export CC_PREFIX=
echo SELFHOST_REBOOTSTRAP
./cc -c -o seedcc.o workcc.c
./cc -nostdlib -o seedcc seedcc.o libtcc.o runtime.o
./seedcc -o ../ar/ar ../ar/ar.c
./seedcc -DRANLIB -o ../ar/ranlib ../ar/ar.c
cd /build/sdk/lib
../bootstrap/seedcc -r -o crt.o ../bootstrap/crt.o
make
cd /build/sdk/bootstrap
./seedcc -DSRVROS_ARCHIVES -c -o workcc.o workcc.c
./seedcc -nostdlib -o workcc workcc.o libtcc.o crt.o ../lib/libc.a
./workcc --version
./workcc -DSRVROS_ARCHIVES -c -o live.o tinycc/cc.c
# Large translation units such as sqlite3.c need libtcc's mapped allocations.
# Keep bootstrap compiler behavior unchanged, then use the same mapping
# profile as the developer compiler for the installed driver.
./workcc -Itinycc -DSRVROS_BIG_HEAP -c -o live-tcc.o tinycc/libtcc.c
cd tinycc
../workcc -r -o ../live-parts.o tccpp.o tccgen.o tccelf.o tccrun.o x86_64-gen.o x86_64-link.o i386-asm.o tccasm.o
cd ..
./workcc -o livecc live.o live-tcc.o live-parts.o
./workcc -o ../ar/livear ../ar/ar.c
./workcc -DRANLIB -o ../ar/liveranlib ../ar/ar.c
echo SELFHOST_ARCHIVES
cd /build/sdk/gmake
/fat/bin/sh build.sh
./gmake --version
./gmake -f smoke.mk CC=/build/sdk/bootstrap/workcc smoke
echo SELFHOST_TOOLCHAIN
cd /build/sdk/elftools
/build/sdk/bootstrap/workcc -o elftools elftools.c
./elftools nm -g ../lib/crt.o
./elftools size ../lib/libc.a
/build/sdk/bootstrap/workcc -DHAVE_CONFIG_H -I../nasm -c -o insnsd.o insnsd.c
/build/sdk/bootstrap/workcc -DHAVE_NDISASM -DHAVE_CONFIG_H -I../nasm -o objdump elftools.c disasm.c sync.c insnsd.o ../nasm/insnsb.c insnsn.c regs.c regdis.c ../nasm/nasmlib.c
./objdump -d ../lib/crt.o
echo SELFHOST_ELF
