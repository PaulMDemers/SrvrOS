set -e
cd /build/sdk
/fat/bin/as --64 -o answer.o answer.s
/fat/bin/ar rcS libanswer.a answer.o
/fat/bin/ranlib libanswer.a
/fat/bin/ar t libanswer.a
/fat/bin/nm -g libanswer.a
/fat/bin/size answer.o
/fat/bin/objdump -d answer.o
/fat/bin/objcopy -O binary -j .text answer.o answer.bin
/fat/bin/cc -c -o check.o check.c
/fat/bin/ld -m elf_x86_64 -o check /fat/sdk/lib/crt.o check.o -L. -lanswer -lc
/fat/bin/readelf -l check
/fat/bin/strip -o smaller check
./smaller
/fat/bin/cc -o check check.c -L. -lanswer
./check
cd /build/sdk/gmake
/fat/bin/gmake -f smoke.mk CC=/fat/bin/cc smoke
echo SDK_TOOLS_OK
