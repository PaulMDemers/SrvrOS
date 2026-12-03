#include <srvros/cli.h>
#include <grp.h>
#include <pwd.h>
#include <unistd.h>

int main(int argc, char **argv) {
    int print_uid = 0;
    int print_gid = 0;
    int print_name = 0;
    const char *user = NULL;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (cli_is_help_arg(arg)) {
            cli_puts("usage: id [-u] [-g] [-n] [user]\n");
            return 0;
        }
        if (arg[0] == '-' && arg[1] != '\0') {
            for (int j = 1; arg[j] != '\0'; j++) {
                if (arg[j] == 'u') {
                    print_uid = 1;
                } else if (arg[j] == 'g') {
                    print_gid = 1;
                } else if (arg[j] == 'n') {
                    print_name = 1;
                } else {
                    cli_puts("usage: id [-u] [-g] [-n] [user]\n");
                    return 2;
                }
            }
        } else if (!user) user = arg;
        else return 2;
    }

    uid_t uid=geteuid();
    gid_t gid=getegid();
    if(user) {
        const struct passwd *account=getpwnam(user);
        if(!account) { cli_puts("id: unknown account\n");return 1; }
        uid=account->pw_uid;gid=account->pw_gid;
    }
    const struct passwd *account=getpwuid(uid);
    const struct group *group=getgrgid(gid);
    if (print_uid || print_gid) {
        const char *name=print_uid?(account?account->pw_name:NULL):(group?group->gr_name:NULL);
        if(print_name && !name) { cli_puts("id: account or group name unavailable\n");return 1; }
        if(print_name)cli_puts(name);
        else cli_putn(print_uid?uid:gid);
        cli_puts("\n");
        return 0;
    }
    cli_puts("uid=");cli_putn(uid);
    if(account) { cli_puts("(");cli_puts(account->pw_name);cli_puts(")"); }
    cli_puts(" gid=");cli_putn(gid);
    if(group) { cli_puts("(");cli_puts(group->gr_name);cli_puts(")"); }
    cli_puts(" groups=");cli_putn(gid);
    if(group) { cli_puts("(");cli_puts(group->gr_name);cli_puts(")"); }
    cli_puts("\n");
    return 0;
}
