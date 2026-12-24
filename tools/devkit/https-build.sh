set -e
cd /devkit/sdk
/fat/bin/sh compiler.sh
cd mbedtls
/fat/bin/sh build.sh
/fat/bin/sh smoke.sh
cd ../curl
/fat/bin/sh build.sh
/devkit/sdk/bin/cc -Iinclude -o probe probe.c libcurl.a ../mbedtls/libmbedtls.a ../mbedtls/libmbedx509.a ../mbedtls/libmbedcrypto.a
cp probe ../bin/httpsget
chmod 755 ../bin/httpsget
echo CURL_READY
cd ../git
/fat/bin/sh build.sh
cp git ../bin/git
chmod 755 ../bin/git
echo GIT_HTTPS_READY
