# From a live shell after the native source fetch.
set -e
export PATH=/fat/bin:/
work=/devkit
case "x$1" in
    xsingle) work=/out ;;
    x) ;;
    *) exit 2 ;;
esac
sh $work/os/tools/portkit/unpack/build.sh "$1"
cd $work/os
cc -Ikernel/include -I/out/ports/srvros/portkit -o /build/srvrports tools/portkit/srvrports.c kernel/src/sha256.c
/build/srvrports list
