# Run after fetch.sh in a fresh live session, or reuse the same checkouts.
set -e
export PATH=/fat/bin:/
cd /devkit/bzip2
cc -I/devkit/os/tools/selfhost/native -r -o /build/bz.o bzlib.c blocksort.c compress.c crctable.c decompress.c huffman.c randtable.c
cd /devkit/xz/linux/lib/xz
cc -DXZ_USE_CRC64 -I../../include/linux -I../../../userspace -r -o /build/xz.o xz_crc32.c xz_crc64.c xz_dec_stream.c xz_dec_lzma2.c
cd /out/ports/upstream/cjson
cc -I. -c -o /build/json.o cJSON.c
cd /out/ports/upstream/zlib
cc -I. -r -o /build/z.o adler32.c crc32.c inffast.c inflate.c inftrees.c zutil.c
cd /devkit/os
cc -Ikernel/include -c -o /build/hash.o kernel/src/sha256.c
cd tools/selfhost/native
cc -DXZ_USE_CRC64 -I/devkit/xz/linux/include/linux -I/devkit/bzip2 -I/out/ports/upstream/zlib -I/out/ports/upstream/cjson -I../../../kernel/include -c -o /build/stage.o prepare.c
cd /build
cc -o prepare stage.o hash.o bz.o xz.o z.o json.o
./prepare /devkit/os /out /devkit /build/sdk
