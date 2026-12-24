set -e
cd /devkit/sdk
cp bin/git bin/git-local
chmod 755 bin/git-local
cp /addon/sdk/certs.pem certs.pem
cp -R /addon/sdk/mbedtls /devkit/sdk
cp -R /addon/sdk/curl /devkit/sdk
cp /addon/sdk/httpsget bin/httpsget
chmod 755 bin/httpsget
mkdir -p git/sha1dc
cp /addon/sdk/sha1dc.txt git/sha1dc/LICENSE.txt
cp /addon/sdk/git git/git
cp /addon/sdk/git bin/git
chmod 755 git/git
chmod 755 bin/git
bin/git --version
cd /devkit/sdk/curl
/devkit/sdk/bin/cc -Iinclude -o probe probe.c libcurl.a ../mbedtls/libmbedtls.a ../mbedtls/libmbedx509.a ../mbedtls/libmbedcrypto.a
echo GIT_HTTPS_INSTALLED
