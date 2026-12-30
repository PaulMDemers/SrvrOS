# Build the UEFI live system against newly compiled libraries.
set -e
export PATH=/fat/bin:/
cd /build/sdk/bootstrap
/out/sdk/sdk/bin/gas --version > gas-version
if grep -Fq 'GNU assembler (GNU Binutils) 2.24' gas-version; then profile=-DSRVROS_BINUTILS_224; else profile=; fi
/out/sdk/stage2/gcc $profile -DSRVRPORTS -DSRVROS_GCC14 -DSRVROS_GNU_CXX -DSRVROS_SYSTEM -o workcc driver.c
./workcc --version
/fat/bin/sh /build/sdk/kernel/build.sh
/fat/bin/sh /build/sdk/gcc-tools.sh
cd /build/sdk/nasm
../gmake/gmake -r
cd /build/sdk/uefi
../gmake/gmake -r selector
echo SELFHOST_UEFI
cd /build/sdk/system
../gmake/gmake -r usb
echo GCC_SYSTEM_READY
