/* Build with add.so for DT_NEEDED and without it for RTLD_GLOBAL. */
extern int srvr_add(int, int);
extern int srvr_bias;

int srvr_adjust(int x) {
    return srvr_add(x, srvr_bias);
}
