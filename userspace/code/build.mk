$(NODE_RUNTIME_BUILD)/code-screen: userspace/code/screen.c userspace/code/drawing.h $(USER_LIB_A) $(USER_CRT0_OBJ) userspace/app.ld
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -c $< -o $@.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $@.o $(USER_LIB_A) -o $@

.PHONY: test-node-code
test-node-code: node-frontend-registry-image $(NODE_RUNTIME_ISO) $(NODE_RUNTIME_BUILD)/code-screen $(NODE_RUNTIME_BUILD)/code-pty
	$(PYTHON) tools/node_code.py --build $(NODE_RUNTIME_BUILD) --iso $(NODE_RUNTIME_ISO) \
	    --app $(NODE_RUNTIME_PORT)/npm/react $(NODE_APP_FLAGS)

$(NODE_RUNTIME_BUILD)/Code.app/Contents/bin/code: userspace/code/silver.c userspace/code/drawing.h userspace/code/manifest.json $(USER_LIB_A) $(USER_CRT0_OBJ) userspace/app.ld
	mkdir -p $(@D)
	cp userspace/code/manifest.json $(@D)/../manifest.json
	$(CC) $(USER_CFLAGS) -c $< -o $(NODE_RUNTIME_BUILD)/silver.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $(NODE_RUNTIME_BUILD)/silver.o $(USER_LIB_A) -o $@

.PHONY: node-silver-image test-node-silver
node-silver-image: node-esbuild node-tsgolint node-oxlint $(NODE_RUNTIME_BUILD)/node.stripped $(NODE_RUNTIME_BUILD)/npm $(USER_SH) $(USER_ENV) $(USER_DESKD) $(USER_DESKCLIENT) $(USER_DESKTOOLS) $(USER_DESKTERM) $(USER_DESKFS) $(USER_DESKHELP) $(USER_DESKVIEW) $(USER_IMAGEWORKER) $(NODE_RUNTIME_BUILD)/Code.app/Contents/bin/code
	$(PYTHON) tools/node_npm_exec.py image --build $(NODE_RUNTIME_BUILD) --npm $(V8_SRC)/deps/npm \
	    --sh $(USER_SH) --env $(USER_ENV) --app $(NODE_RUNTIME_PORT)/npm/cli --native-build build --silver

test-node-silver: node-silver-image $(NODE_RUNTIME_ISO) $(NODE_RUNTIME_BUILD)/code-screen $(NODE_RUNTIME_BUILD)/code-pty
	$(PYTHON) tools/node_code.py --silver --build $(NODE_RUNTIME_BUILD) --iso $(NODE_RUNTIME_ISO) \
	    --app $(NODE_RUNTIME_PORT)/npm/react $(NODE_APP_FLAGS)

$(NODE_RUNTIME_BUILD)/code-pty: userspace/code/pty.c $(DESK_WIDGETS_A) $(USER_LIB_A) $(USER_CRT0_OBJ) userspace/app.ld
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -I $(DESK_WIDGETS_INCLUDE) -c $< -o $@.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $@.o $(DESK_WIDGETS_A) $(USER_LIB_A) -o $@

# Reuse the self-hosted Git port and its matched SDK for the editor disk.
CODE_GIT := $(NODE_RUNTIME_BUILD)/code-git
$(CODE_GIT) $(CODE_GIT).licenses &: tools/node_code_git.py userspace/code/publish.patch build/ports/tinycc/.sdk \
    ports/srvros/tinycc/cc.c ports/srvros/ar/stage.py \
    $(wildcard ports/srvros/git/* ports/srvros/curl/* ports/srvros/mbedtls/* ports/upstream/zlib/*.[ch]) \
    ports/upstream/git/git-2.56.1.tar.xz ports/upstream/curl/curl-8.24.0.tar.xz \
    ports/upstream/mbedtls/mbedtls-3.6.8.tar.bz2
	$(PYTHON) tools/node_code_git.py $(CODE_GIT)

test-node-silver test-node-code: $(CODE_GIT) $(CODE_GIT).licenses

$(NODE_RUNTIME_BUILD)/code-sequence: userspace/code/sequence.c $(USER_LIB_A) $(USER_CRT0_OBJ) userspace/app.ld
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -c $< -o $@.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $@.o $(USER_LIB_A) -o $@

test-node-silver test-node-code: $(NODE_RUNTIME_BUILD)/code-sequence
