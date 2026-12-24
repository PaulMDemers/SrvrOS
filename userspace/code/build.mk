$(NODE_RUNTIME_BUILD)/code-screen: userspace/code/screen.c $(USER_LIB_A) $(USER_CRT0_OBJ) userspace/app.ld
	mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -c $< -o $@.o
	$(LD) $(USER_APP_LDFLAGS) $(USER_CRT0_OBJ) $@.o $(USER_LIB_A) -o $@

.PHONY: test-node-code
test-node-code: node-frontend-registry-image $(NODE_RUNTIME_ISO) $(NODE_RUNTIME_BUILD)/code-screen
	$(PYTHON) tools/node_code.py --build $(NODE_RUNTIME_BUILD) --iso $(NODE_RUNTIME_ISO) \
	    --app $(NODE_RUNTIME_PORT)/npm/react $(NODE_APP_FLAGS)
