# Run under the SrvrOS shell after tools/selfhost/native/fetch.sh.
set -e
export PATH=/fat/bin:/
work=/devkit
case "x$1" in
    xsingle) work=/out ;;
    x) ;;
    *) exit 2 ;;
esac
cd $work/bzip2
cc -I$work/os/tools/selfhost/native -r -o /build/unpack-bz.o bzlib.c blocksort.c compress.c crctable.c decompress.c huffman.c randtable.c
cd $work/xz/linux/lib/xz
cc -DXZ_USE_CRC64 -I$work/os/tools/portkit/unpack -I../../include/linux -I../../.. -r -o /build/unpack-xz.o xz_crc32.c xz_crc64.c xz_dec_stream.c xz_dec_lzma2.c
cd /out/ports/upstream/zlib
cc -I. -r -o /build/unpack-z.o adler32.c crc32.c inffast.c inflate.c inftrees.c zutil.c
cd $work/os/tools/portkit/unpack
cc -DXZ_USE_CRC64 -I$work/xz/linux/include/linux -I$work/bzip2 -I/out/ports/upstream/zlib -c -o /build/unpack.o unpack.c
cd /build
cc -o unpack unpack.o unpack-bz.o unpack-xz.o unpack-z.o
