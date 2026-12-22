/* Run from the OS root on Linux:
 * cc -std=c11 -ffreestanding -Wall -Wextra -Werror -Iuserspace/lib/include \
 *    -Ishared/include userspace/lib/src/posix_wchar.c tools/test_wchar_strings.c \
 *    -o build/test-wchar && build/test-wchar
 */
#include <errno.h>
#include <stdlib.h>
#include <wchar.h>

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

int main(void) {
    wchar_t dest[12];
    wmemset(dest, L'!', 12);
    CHECK(wcscpy(dest, L"hi") == dest && !wcscmp(dest, L"hi"));
    CHECK(dest[3] == L'!');
    CHECK(wcscat(dest, L"-") == dest && !wcscmp(dest, L"hi-"));
    CHECK(wcsncat(dest, L"xyz", 2) == dest && !wcscmp(dest, L"hi-xy"));
    CHECK(dest[6] == L'!');
    CHECK(wcsncat(dest, L"more", 0) == dest && !wcscmp(dest, L"hi-xy"));
    CHECK(wcsncat(dest, L"Z", 4) == dest && !wcscmp(dest, L"hi-xyZ"));
    CHECK(dest[7] == L'!');
    CHECK(wcsncpy(dest, L"abc", 2) == dest && dest[1] == L'b' && dest[2] == L'-');
    CHECK(wcsncpy(dest, L"Q", 4) == dest && dest[0] == L'Q');
    CHECK(!dest[1] && !dest[2] && !dest[3] && dest[4] == L'y');
    CHECK(wcsncpy(dest, L"", 0) == dest && dest[0] == L'Q');
    CHECK(wcsncmp(L"x", L"y", 0) == 0 && wcsncmp(L"ab", L"ac", 1) == 0);
    CHECK(wcsncmp(L"ab", L"ac", 2) < 0 && wcsncmp(L"aa", L"a", 2) > 0);
    CHECK(wcsncmp(L"end\0x", L"end\0y", 5) == 0);

    wchar_t a[] = L"::left:;right;", b[] = L"A,B";
    wchar_t *p = 0, *q = 0;
    CHECK(!wcscmp(wcstok(a, L":", &p), L"left"));
    CHECK(!wcscmp(wcstok(b, L",", &q), L"A"));
    CHECK(!wcscmp(wcstok(0, L";", &p), L"right"));
    CHECK(!wcscmp(wcstok(0, L"", &q), L"B"));
    CHECK(!wcstok(0, L";", &p) && !wcstok(0, L",", &q));
    CHECK(!wcstok(0, L";", &p));

    char narrow[] = "????";
    CHECK(mbstowcs(0, "abc", 0) == 3 && wcstombs(0, L"abc", 1) == 3);
    wmemset(dest, L'!', 12);
    CHECK(mbstowcs(dest, "abc", 2) == 2 && dest[1] == L'b' && dest[2] == L'!');
    CHECK(mbstowcs(dest, "\xff", 2) == 1 && dest[0] == 255 && !dest[1]);
    CHECK(wcstombs(narrow, L"abc", 2) == 2 && narrow[1] == 'b' && narrow[2] == '?');
    CHECK(wcstombs(narrow, L"x", 3) == 1 && narrow[0] == 'x' && !narrow[1]);
    wchar_t unrepresentable[] = {128, 0};
    errno = 0;
    CHECK(wcstombs(narrow, unrepresentable, 0) == 0 && narrow[0] == 'x');
    CHECK(wcstombs(narrow, unrepresentable, 3) == (size_t)-1 && errno == EILSEQ);
    errno = 0;
    CHECK(wcstombs(0, unrepresentable, 0) == (size_t)-1 && errno == EILSEQ);
    return 0;
}
