/* Runs only in the disposable ext2 USB smoke image. Exercise SYS_RENAME
 * via the process layer, including the separate file replacement hook. */
#include <srvros/sys.h>

int main(void) {
    if(srv_mkdir("/vol/archive") || srv_mkdir("/vol/archive/empty")) return 1;
    long fd=srv_open("/vol/nested/link");
    if(fd<0 || srv_rename("/vol/nested","/vol/tree")>=0 || srv_close(fd)) return 2;
    if(srv_rename("/vol/nested","/vol/tree") ||
       srv_rename("/vol/tree","/vol/archive/empty") ||
       srv_rename("/vol/archive","/vol/archive/empty/cycle")>=0) return 3;
    if(srv_rename("/vol/archive/empty/New.txt","/vol/hello")) return 4;
    srv_puts("ext2 rename guest PASS\n");
    return 0;
}
