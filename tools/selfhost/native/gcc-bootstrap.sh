# Start from a live TinyCC image and an empty /out populated by fetch.sh.
set -e
export PATH=/build:/fat/bin:/
cd /out
test ! -e sdk
test ! -e local
mkdir sdk
sh os/tools/portkit/build.sh bootstrap
srvrports fetch binutils mpc
srvrports install binutils mpc python3 awk gcc
srvrports check binutils mpc python3 awk gcc
echo GCC_PREREQUISITES_READY
export PYTHONHOME=/out/local
export py=/out/local/bin/python3
export recipe=/out/ports/srvros/gcc49
export sdk=/out/os/tools/selfhost/native/gcc-sdk.py
cd /out/sdk
unpack --strip-components=1 --subtree=lib ../ports/upstream/tinycc/tcc-0.9.27.tar.bz2 tinycc
$py -B -S $sdk stage
sh $recipe/start.sh
$py -B -S $sdk runtime
archive=gcc-4.9.4.tar.bz2
url=https://gcc.gnu.org/pub/gcc/releases/gcc-4.9.4/gcc-4.9.4.tar.bz2
curl -q -fsSL --proto =https --proto-redir =https --retry 2 --max-time 3600 --max-filesize 90097606 -o $archive $url
$py -B -S $recipe/stage.py $archive
unpack --strip-components=1 --files-from=$recipe/live.files $archive gcc49
sh $recipe/build.sh
sh runtime.sh
$py -B -S $sdk prune
archive=gcc-14.4.0.tar.xz
url=https://gcc.gnu.org/pub/gcc/releases/gcc-14.4.0/gcc-14.4.0.tar.xz
curl -q -fsSL --proto =https --proto-redir =https --retry 2 --max-time 3600 --max-filesize 91586872 -o $archive $url
$py -B -S $sdk verify
unpack --strip-components=1 --files-from=../ports/srvros/gcc14/live.files $archive src
unpack --strip-components=1 --files-from=../ports/srvros/binutils/live.files ../distfiles/binutils-2.24.tar.bz2 bfd
sh port/start.sh --bridge
sh port/rebuild.sh
sh port/gcc-install.sh
echo GCC_BOOTSTRAP_READY
