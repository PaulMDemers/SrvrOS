# Keep each compound command inside the shell's 512 byte input buffer.
set -e
export PATH=/fat/bin:/
case "$1:$2:$3:$#" in
    prepare:::1) /fat/bin/sh /out/os/tools/selfhost/native/prepare.sh single ;;
    build:::1) /fat/bin/sh /build/sdk/rebuild.sh usb ;;
    build:app:Sketch:3) cd /out/os/userspace/apps/desksketch; make ;;
    build:kernel::2|build:kernel:clean:3) /fat/bin/sh /out/srvros-work/kernel.sh $3 ;;
    package:::1) /fat/bin/sh /out/srvros-work/package.sh ;;
    *) echo 'usage: srvr prepare | build [kernel [clean] | app Sketch] | package'; exit 2 ;;
esac
