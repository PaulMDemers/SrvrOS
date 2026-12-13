#include <srvros/cli.h>
#include <pwd.h>
#include <unistd.h>

int main(int argc, char **argv) {
    if (argc > 1 && cli_is_help_arg(argv[1])) {
        cli_puts("usage: whoami\n");
        return 0;
    }
    const struct passwd *account=getpwuid(geteuid());
    if(!account) { cli_puts("whoami: account name unavailable\n");return 1; }
    cli_puts(account->pw_name);
    cli_puts("\n");
    return 0;
}
