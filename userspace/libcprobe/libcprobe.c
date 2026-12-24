#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <locale.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
#include <srvros/sys.h>

static int fail(const char *step) {
    printf("libcprobe: fail %s errno=%d\n", step, errno);
    return 1;
}

static int check_heap_blocks(void) {
    /* Exercise both sides of the former 8192-block traversal cutoff. */
    enum { count = 9000 };
    unsigned char *blocks[count];
    for (int i = 0; i < count; ++i) {
        blocks[i] = malloc(32);
        if (!blocks[i]) return fail("many-small-blocks");
        blocks[i][31] = (unsigned char)i;
    }
    for (int i = 0; i < count; i += 2) free(blocks[i]);
    for (int i = count - 1; i >= 0; i -= 2) {
        if (blocks[i][31] != (unsigned char)i) return fail("block-contents");
        free(blocks[i]);
    }
    void *end = sbrk(0);
    void *large = malloc(count * 32);
    if (!large || sbrk(0) != end) return fail("merged-blocks");
    free(large);
    puts("libcprobe: heap blocks ok");
    return 0;
}

static int check_alloc_overflow(void) {
    volatile size_t huge = SIZE_MAX;
    errno = 0;
    void *p = malloc(huge);
    if (p || errno != ENOMEM) { free(p); return fail("malloc-overflow"); }
    void *sentinel = (void *)(uintptr_t)1;
    if (posix_memalign(&sentinel, 16, huge) != ENOMEM ||
        sentinel != (void *)(uintptr_t)1) return fail("memalign-overflow");
    puts("libcprobe: allocation bounds ok");
    return 0;
}

static int check_string_helpers(void) {
    char buffer[32];
    char error_text[32];
    memset(buffer, 0, sizeof(buffer));
    if (mempcpy(buffer, "abc", 3) != buffer + 3 ||
        memcmp(buffer, "abc", 3) != 0) {
        return fail("mempcpy");
    }
    memset(buffer, 'x', sizeof(buffer));
    if (stpncpy(buffer, "srvros", 3) != buffer + 3 ||
        memcmp(buffer, "srv", 3) != 0) {
        return fail("stpncpy-trunc");
    }
    memset(buffer, 'x', sizeof(buffer));
    if (stpncpy(buffer, "os", 5) != buffer + 2 ||
        memcmp(buffer, "os\0\0\0", 5) != 0) {
        return fail("stpncpy-pad");
    }
    char *copy = strndup("srvros-libc", 6);
    if (copy == 0 || strcmp(copy, "srvros") != 0) {
        free(copy);
        return fail("strndup");
    }
    free(copy);
    if (strerror_r(EINVAL, error_text, sizeof(error_text)) != 0 ||
        strstr(error_text, "invalid") == 0) {
        return fail("strerror_r");
    }
    if (strerror_r(EINVAL, error_text, 4) != ERANGE ||
        error_text[3] != '\0') {
        return fail("strerror_r-range");
    }
    puts("libcprobe: string ok");
    return 0;
}

static int check_number_bounds(void) {
    char *end;errno=0;
    if (strtoll("0", &end, 0) != 0 || *end) return fail("integer-zero");
    errno=0;
    if (strtoull("18446744073709551615!", &end, 10) != ULLONG_MAX || *end != '!' || errno) return fail("integer-unsigned-max");
    errno=0;
    if (strtoll("9223372036854775808!", &end, 10) != LLONG_MAX || *end != '!' || errno != ERANGE) return fail("integer-overflow");
    errno=0;
    if (strtoll("-9223372036854775808", &end, 10) != LLONG_MIN || *end || errno) return fail("integer-min");
    if (strtoull("-18446744073709551615", &end, 10) != 1 || *end) return fail("integer-unsigned-negative");
    errno=0;
    double value=strtod("-1e214748364799999999999tail",&end);
    if(!isinf(value) || !signbit(value) || errno!=ERANGE || strcmp(end,"tail")) return fail("number-overflow");
    errno=0;value=strtod("1e-214748364899999999999tail",&end);
    if(value!=0.0 || errno!=ERANGE || strcmp(end,"tail")) return fail("number-underflow");
    errno=EDOM;value=strtod("-0e999999999999999999",&end);
    if(value!=0.0 || !signbit(value) || errno!=EDOM || *end) return fail("number-zero");
    errno=0;float small=strtof("1e39",&end);
    if(!isinf(small) || errno!=ERANGE || *end) return fail("number-float");
    if(strtod("0xABCp-3x",&end)!=343.5 || *end!='x') return fail("number-hex");
    if(strtod("1.00000000000000011102230246251565404236316680908203125",0)!=1.0)
        return fail("number-tie-even");
    float rounded=strtof("1.000000059604644775390625000000000000000000000000000001",0);
    uint32_t bits;memcpy(&bits,&rounded,sizeof(bits));
    if(bits!=0x3f800001u) return fail("number-float-double-rounding");
    if(!isnan(strtod("nan(payload)",&end)) || *end) return fail("number-nan");
    puts("libcprobe: number bounds ok");return 0;
}

static int check_format_scan_convert(void) {
    char buffer[96];
    char word[16];
    char scanset[16];
    char *end = 0;
    int number = 0;
    unsigned hex = 0;
    double floating = 0.0;
    int consumed = 0;
    int needed = snprintf(buffer,
        sizeof(buffer),
        "%s:%04d:%#x:%.2f:%c",
        "fmt",
        23,
        0x2a,
        1.25,
        'Z');
    if (needed != 20 || strcmp(buffer, "fmt:0023:0x2a:1.25:Z") != 0) {
        return fail("snprintf");
    }
    if (snprintf(buffer, 8, "abcdef%d", 12) != 8 ||
        strcmp(buffer, "abcdef1") != 0) {
        return fail("snprintf-trunc");
    }
    if (sscanf("scan -12 2a word 4.5",
            "scan %d %x %15s %lf%n",
            &number,
            &hex,
            word,
            &floating,
            &consumed) != 4 ||
        number != -12 ||
        hex != 0x2a ||
        strcmp(word, "word") != 0 ||
        (int)(floating * 10.0) != 45 ||
        consumed <= 0) {
        return fail("sscanf-basic");
    }
    if (sscanf("key=value,123;tail", "%15[^=]=%15[^,],%*3[0-9];%15[a-z]",
            word,
            scanset,
            buffer) != 3 ||
        strcmp(word, "key") != 0 ||
        strcmp(scanset, "value") != 0 ||
        strcmp(buffer, "tail") != 0) {
        return fail("sscanf-scanset");
    }
    errno = 0;
    long value = strtol("  -0x2a!", &end, 0);
    if (value != -42 || end == 0 || *end != '!') {
        return fail("strtol");
    }
    unsigned long long octal = strtoull("77x", &end, 8);
    if (octal != 63 || end == 0 || *end != 'x') {
        return fail("strtoull");
    }
    double parsed = strtod("12.5e1x", &end);
    if ((int)parsed != 125 || end == 0 || *end != 'x') {
        return fail("strtod");
    }
    intmax_t max_value = strtoimax("-17z", &end, 10);
    if (max_value != -17 || end == 0 || *end != 'z') {
        return fail("strtoimax");
    }
    puts("libcprobe: format/scan/convert ok");
    return 0;
}

static int check_locale_helpers(void) {
    if (strcmp(setlocale(LC_ALL, 0), "C") != 0 ||
        strcmp(setlocale(LC_ALL, "C"), "C") != 0 ||
        setlocale(LC_ALL, "en_US.UTF-8") != 0) {
        return fail("setlocale");
    }
    struct lconv *lc = localeconv();
    if (lc == 0 || strcmp(lc->decimal_point, ".") != 0) {
        return fail("localeconv");
    }
    locale_t locale = newlocale(LC_ALL_MASK, "C", 0);
    if (locale == 0 ||
        strtod_l("3.5", 0, locale) != 3.5 ||
        strtoll_l("-8", 0, 10, locale) != -8 ||
        strtoull_l("10", 0, 16, locale) != 16) {
        return fail("locale-numeric");
    }
    if (uselocale(locale) == 0) {
        return fail("uselocale");
    }
    freelocale(locale);
    puts("libcprobe: locale ok");
    return 0;
}

static int check_stdio_lines(void) {
    FILE *file = fopen("/fat/libcprobe-lines.txt", "w");
    if (file == 0 ||
        fputs("alpha\nbeta:gamma\n", file) < 0 ||
        fflush_unlocked(file) != 0 ||
        fclose(file) != 0) {
        return fail("stdio-write");
    }

    file = fopen("/fat/libcprobe-lines.txt", "r");
    if (file == 0) {
        return fail("stdio-open");
    }
    if (fileno_unlocked(file) < 0) {
        fclose(file);
        return fail("fileno_unlocked");
    }
    char *line = 0;
    size_t capacity = 0;
    ssize_t got = getline(&line, &capacity, file);
    if (got != 6 || strcmp(line, "alpha\n") != 0) {
        free(line);
        fclose(file);
        return fail("getline");
    }
    got = getdelim(&line, &capacity, ':', file);
    if (got != 5 || strcmp(line, "beta:") != 0) {
        free(line);
        fclose(file);
        return fail("getdelim");
    }
    int c = getc_unlocked(file);
    if (c != 'g' || ungetc(c, file) != 'g' || fgetc_unlocked(file) != 'g') {
        free(line);
        fclose(file);
        return fail("getc_unlocked");
    }
    free(line);
    fclose(file);
    unlink("/fat/libcprobe-lines.txt");
    puts("libcprobe: stdio lines ok");
    return 0;
}

static int check_temp_env(void) {
    char template_path[] = "/fat/libcprobe-XXXXXX";
    int fd = mkstemp(template_path);
    if (fd < 0 ||
        write(fd, "tmp", 3) != 3 ||
        close(fd) != 0 ||
        access(template_path, R_OK | W_OK) != 0) {
        if (fd >= 0) {
            close(fd);
        }
        return fail("mkstemp");
    }
    unlink(template_path);
    if (setenv("LIBCPROBE", "yes", 1) != 0 ||
        strcmp(getenv("LIBCPROBE"), "yes") != 0 ||
        unsetenv("LIBCPROBE") != 0 ||
        getenv("LIBCPROBE") != 0) {
        return fail("environment");
    }
    puts("libcprobe: temp/env ok");
    return 0;
}

static int check_time_wchar(void) {
    time_t zero = 0;
    struct tm tm;
    char text[32];
    wchar_t wide[32];
    if (gmtime_r(&zero, &tm) != &tm ||
        tm.tm_year != 70 ||
        tm.tm_mon != 0 ||
        strftime(text, sizeof(text), "%%", &tm) != 1 ||
        strcmp(text, "%") != 0) {
        return fail("strftime");
    }
    if (wcsftime(wide, sizeof(wide) / sizeof(wide[0]), L"%%", &tm) != 1 ||
        wide[0] != L'%' ||
        wide[1] != 0) {
        return fail("wcsftime");
    }
    if (wcscmp(L"abc", L"abc") != 0 ||
        wcschr(L"abc", L'b') == 0 ||
        wctype("digit") == 0 ||
        !iswctype(L'7', wctype("digit"))) {
        return fail("wchar");
    }
    puts("libcprobe: time/wchar ok");
    return 0;
}

static int check_process_info(void) {
    struct srv_process_info info;long index=0;int found=0;
    while((index=srv_proc_list(index,&info))>0) if(info.pid==(uint64_t)getpid()) {
        if(info.parent_pid!=(uint64_t)getppid() || !info.user_mapped_bytes || info.user_mapped_bytes%4096 ||
            !memchr(info.name,0,sizeof(info.name)) || !memchr(info.state,0,sizeof(info.state))) return fail("process-details");
        found=1;
    }
    if(index<0 || !found) return fail("process-list");
    struct legacy_info { uint64_t abi_version,struct_size,pid;char name[64],state[24]; };
    struct { struct legacy_info value;uint64_t guard; } old={.value={.abi_version=SRV_ABI_VERSION,.struct_size=sizeof(struct legacy_info)},.guard=0x123456789abcdef0ULL};
    if(srv_syscall2(SYS_PROC_LIST,0,(long)&old.value)<=0 || old.guard!=0x123456789abcdef0ULL ||
        !old.value.pid || old.value.struct_size!=sizeof(info)) return fail("process-legacy-size");
    old.value.abi_version=UINT64_MAX;old.value.struct_size=sizeof(old.value);
    if(srv_syscall2(SYS_PROC_LIST,0,(long)&old.value)!=-1 || old.guard!=0x123456789abcdef0ULL) return fail("process-bad-abi");
    puts("libcprobe: process details and legacy-size ABI ok");return 0;
}

int check_posix_readiness(void);
int main(void) {
    puts("libcprobe: start");
    if (check_heap_blocks() != 0 || check_alloc_overflow() != 0 || check_string_helpers() != 0 ||
        check_number_bounds() != 0 || check_format_scan_convert() != 0 ||
        check_locale_helpers() != 0 ||
        check_stdio_lines() != 0 ||
        check_temp_env() != 0 ||
        check_time_wchar() != 0 ||
        check_process_info() != 0 || check_posix_readiness() != 0) {
        return 1;
    }
    puts("libcprobe: ok");
    return 0;
}
