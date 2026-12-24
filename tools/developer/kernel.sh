set -e
cd /build/sdk/kernel
cc -I. -Ikernel/include -o /build/incremental /out/srvros-work/incremental.c kernel/src/sha256.c
cc -I. -o kbuild kbuild.c
/build/incremental
./kbuild link
