# Start after fetch.sh single on a fresh /out and a Clang-enabled live USB.
set -e
export PATH=/build:/fat/bin:/
cd /out
test -f /clang.tar.xz
test ! -e sdk
test ! -e local
mkdir sdk
sh os/tools/portkit/build.sh bootstrap
srvrports fetch binutils mpc
srvrports install binutils mpc python3 awk
srvrports check binutils mpc python3 awk
echo GCC_PREREQUISITES_READY
export PYTHONHOME=/out/local
archive=/out/sdk/gcc-14.4.0.tar.xz
url=https://gcc.gnu.org/pub/gcc/releases/gcc-14.4.0/gcc-14.4.0.tar.xz
curl -q -fsSL --proto =https --proto-redir =https --retry 2 --max-time 3600 --max-filesize 91586872 -o $archive $url
cd /out/sdk
/out/local/bin/python3 -B -S ../os/tools/selfhost/native/gcc-sdk.py verify
unpack --strip-components=1 --files-from=../ports/srvros/gcc14/live.files $archive src
unpack --strip-components=1 --files-from=../ports/srvros/binutils/live.files ../distfiles/binutils-2.24.tar.bz2 bfd
unpack --strip-components=1 --subtree=lib ../ports/upstream/tinycc/tcc-0.9.27.tar.bz2 tinycc
unpack /clang.tar.xz sdk
/out/local/bin/python3 -B -S ../os/tools/selfhost/native/gcc-sdk.py stage
sh runtime.sh
sh port/start.sh
sh port/rebuild.sh
sh port/gcc-install.sh
echo GCC_BOOTSTRAP_READY
