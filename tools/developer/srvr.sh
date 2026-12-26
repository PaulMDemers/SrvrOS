# Keep each compound command inside the shell's 512 byte input buffer.
set -e
export PATH=/fat/bin:/
case "$1:$2:$3:$#" in
    prepare:gcc::2) /fat/bin/sh /out/os/tools/selfhost/native/prepare.sh single gcc ;;
    build:gcc::2) /fat/bin/sh /build/sdk/gcc.sh ;;
    check:gcc::2) /fat/bin/sh /out/sdk/port/verify.sh ;;
    build:app:Sketch:4)
        test "$4" = gcc
        cd /out/os/userspace/apps/desksketch
        export CC_PREFIX=/out/sdk/stage2/g
        make ;;
    prepare:::1) /fat/bin/sh /out/os/tools/selfhost/native/prepare.sh single ;;
    build:::1) /fat/bin/sh /build/sdk/rebuild.sh usb ;;
    build:app:Sketch:3) cd /out/os/userspace/apps/desksketch; make ;;
    build:kernel::2|build:kernel:clean:3) /fat/bin/sh /out/srvros-work/kernel.sh $3 ;;
    package:::1) /fat/bin/sh /out/srvros-work/package.sh ;;
    *) echo 'usage: srvr prepare [gcc] | build [gcc | kernel [clean] | app Sketch [gcc]] | check gcc | package'; exit 2 ;;
esac
