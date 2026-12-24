set -e
case "x$1" in xusb) target=usb ;; x|xiso) target=all ;; *) echo "usage: rebuild.sh [iso|usb]"; exit 2 ;; esac
/fat/bin/sh /build/sdk/toolchain.sh
/fat/bin/sh /build/sdk/net/build.sh
cd /build/sdk/i386
/build/sdk/gmake/gmake -r
cd /build/sdk/nasm
/build/sdk/gmake/gmake -r
cd /build/sdk/bios
/build/sdk/gmake/gmake -r
echo SELFHOST_LIMINE
cd /build/sdk/uefi
/build/sdk/gmake/gmake -r
echo SELFHOST_UEFI
cd /build/sdk/kernel
/build/sdk/gmake/gmake -r
echo SELFHOST_KERNEL
cd /build/sdk/system
/build/sdk/gmake/gmake -r "$target"
echo SELFHOST_COMPLETE
