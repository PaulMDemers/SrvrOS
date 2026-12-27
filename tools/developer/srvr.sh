# Keep each compound command inside the shell's 512 byte input buffer.
set -e
export PATH=/fat/bin:/
case "$1:$2:$3:$4:$#" in
    prepare:gcc:::2) sh /out/os/tools/selfhost/native/prepare.sh single gcc; exit $? ;;
    build:gcc:::2) sh /build/sdk/gcc.sh; exit $? ;;
    check:gcc:::2) sh /out/sdk/port/verify.sh; exit $? ;;
    build:app:Sketch:gcc:4) cd /out/os/userspace/apps/desksketch; export CC_PREFIX=/out/sdk/stage2/g; make; exit $? ;;
esac
case "$1:$2:$3:$#" in
    prepare:::1) sh /out/os/tools/selfhost/native/prepare.sh single ;;
    build:::1) sh /build/sdk/rebuild.sh usb ;;
    build:app:Sketch:3) cd /out/os/userspace/apps/desksketch; make ;;
    build:kernel::2|build:kernel:clean:3) sh /out/srvros-work/kernel.sh $3 ;;
    package:::1) sh /out/srvros-work/package.sh ;;
    *) echo 'usage: srvr prepare [gcc] | build [gcc | kernel [clean] | app Sketch [gcc]] | check gcc | package'; exit 2 ;;
esac
