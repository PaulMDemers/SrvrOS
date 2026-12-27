# Run after fetch.sh in a fresh live session, or reuse the same checkouts.
set -e
export PATH=/fat/bin:/
work=/devkit
case "x$1" in xsingle) work=/out ;; x) ;; *) exit 2 ;; esac
case "x$2" in
    xgcc) export PATH=/out/sdk/stage2:/fat/bin:/
          cc=/out/sdk/stage2/gcc
          profile=-DSRVROS_SYSTEM_GCC ;;
    x) cc=cc; profile= ;;
    *) exit 2 ;;
esac
cd $work/bzip2
$cc -I$work/os/tools/selfhost/native -r -o /build/bz.o bzlib.c blocksort.c compress.c crctable.c decompress.c huffman.c randtable.c
cd $work/xz/linux/lib/xz
$cc -DXZ_USE_CRC64 -I../../include/linux -I../../../userspace -r -o /build/xz.o xz_crc32.c xz_crc64.c xz_dec_stream.c xz_dec_lzma2.c
cd /out/ports/upstream/cjson
$cc -I. -c -o /build/json.o cJSON.c
cd /out/ports/upstream/zlib
$cc -I. -r -o /build/z.o adler32.c crc32.c inffast.c inflate.c inftrees.c zutil.c
cd $work/os
$cc -Ikernel/include -c -o /build/hash.o kernel/src/sha256.c
cd tools/selfhost/native
$cc $profile -DXZ_USE_CRC64 -I$work/xz/linux/include/linux -I$work/bzip2 -I/out/ports/upstream/zlib -I/out/ports/upstream/cjson -I../../../kernel/include -c -o /build/stage.o prepare.c
cd /build
$cc -o prepare stage.o hash.o bz.o xz.o z.o json.o
./prepare $work/os /out $work /build/sdk
