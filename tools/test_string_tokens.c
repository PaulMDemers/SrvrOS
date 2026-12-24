/* Linux host check from the OS root:
 * cc -std=c11 -ffreestanding -Wall -Wextra -Werror -Iuserspace/lib/include \
 *    -Ishared/include userspace/lib/src/posix_string.c tools/test_string_tokens.c \
 *    -o build/test-tokens && build/test-tokens
 */
#include <string.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

int main(void) {
    char flags[] = "  -v   -j 1 ";
    char paths[] = "::/build/sdk::/fat/sdk:";
    char two[] = "left,right";
    char only[] = "::", empty[] = "";
    char *a, *b;

    CHECK(strtok(flags, " ") == flags + 2 && !strcmp(flags + 2, "-v"));
    CHECK(!strcmp(strtok_r(paths, ":", &a), "/build/sdk"));
    CHECK(!strcmp(strtok_r(two, ",", &b), "left"));
    CHECK(!strcmp(strtok(0, " "), "-j"));
    CHECK(!strcmp(strtok_r(0, ":", &a), "/fat/sdk"));
    CHECK(!strcmp(strtok_r(0, "", &b), "right"));
    CHECK(!strcmp(strtok(0, ""), "1 "));
    CHECK(!strtok(0, " ") && !strtok(0, " "));
    CHECK(!strtok_r(0, ":", &a) && !strtok_r(0, ",", &b));
    CHECK(!strtok_r(only, ":", &a) && !strtok_r(0, ":", &a));
    CHECK(!strtok(empty, " "));
    return 0;
}
