#include <arpa/inet.h>
#include <setjmp.h>
#include <stdio.h>
#include <sys/socket.h>
#include <sys/utsname.h>
#include <unistd.h>

int main()
{
    jmp_buf state;
    int returned = setjmp(state);
    if (!returned)
        longjmp(state, 42);
    if (returned != 42)
        return 1;

    if (htonl(0x01020304u) != 0x04030201u || ntohl(0x01020304u) != 0x04030201u ||
        htons(0x0102u) != 0x0201u || ntohs(0x0102u) != 0x0201u)
        return 2;

    struct utsname information = {};
    if (uname(&information) || !information.sysname[0])
        return 3;

    int sockets[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sockets))
        return 4;
    char data = 0;
    if (write(sockets[0], "x", 1) != 1 || read(sockets[1], &data, 1) != 1 || data != 'x')
        return 5;
    if (close(sockets[0]) || close(sockets[1]))
        return 6;

    puts("FOUNDATION_SDK_ABI_PASS");
    return 0;
}
