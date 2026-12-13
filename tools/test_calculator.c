#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/apps/desktools/calculator.h"
static void scientific(void) {
    double x;
    assert(!desk_calculate("200 + 10%", &x) && x == 220);
    assert(!desk_calculate("200 - 10%", &x) && x == 180);
    assert(!desk_calculate("200 × 10%", &x) && x == 20);
    assert(!desk_calculate("2^3^2", &x) && x == 512);
    assert(!desk_calculate("−2^2 + 2^-2", &x) && x == -3.75);
    assert(!desk_calculate("5! + 17 mod 5 + abs(-2) + inv(2)", &x) && x == 124.5);
    assert(!desk_calculate("root(-27,3) + sqr(2) + log(100)", &x) && fabs(x - 3) < 1e-14);
    assert(!desk_calculate("ln(e) + exp(0) + cos(π)", &x) && fabs(x - 1) < 1e-14);
    assert(!desk_calculate_angle("sin(30) + asin(0.5)/60", 1, &x) && fabs(x - 1) < 1e-14);
    assert(!desk_calculate("sin(1e20)", &x) && fabs(x + .6452512852657808) < 1e-14);
    const char *invalid[] = {"sqrt(-1)", "(-2)^0.5", "171!", "(-1)!", "2.5!", "log(0)", "exp(1000)",
        "root(2,0)", "1 mod 0", "sin 30", "sin()", "pi3", "0^-1"};
    for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); i++)
        assert(desk_calculate(invalid[i], &x));
    assert(desk_calculate_angle("tan(90)", 1, &x));
}

static void programmer(void) {
    struct calc_program_options options = {10,64,0};
    uint64_t value;
    char formatted[72];
    assert(!desk_calculate_program("0xFF AND 0x0F", options, &value) && value == 15);
    assert(!desk_calculate_program("0b1010 XOR (0o10 | 1)", options, &value) && value == 3);
    assert(!desk_calculate_program("1 << 2 + 3", options, &value) && value == 32);
    assert(!desk_calculate_program("18446744073709551615", options, &value) && value == UINT64_MAX);
    desk_calculate_format_integer(formatted, value, options);
    assert(!strcmp(formatted, "18446744073709551615"));
    options.base = 2;
    desk_calculate_format_integer(formatted, value, options);
    assert(strlen(formatted) == 66 && !desk_calculate_program(formatted, options, &value) && value == UINT64_MAX);
    options = (struct calc_program_options){16,8,0};
    assert(!desk_calculate_program("FF + 2", options, &value) && value == 1);
    assert(!desk_calculate_program("0B11", options, &value) && value == 0x11);
    assert(!desk_calculate_program("FF >> 1", options, &value) && value == 127);
    options.signed_values = 1;
    assert(!desk_calculate_program("FF >> 1", options, &value) && value == 255);
    assert(!desk_calculate_program("80 / -1", options, &value) && value == 128);
    options.base = 10;
    desk_calculate_format_integer(formatted, 255, options);
    assert(!strcmp(formatted, "-1"));
    assert(desk_calculate_program("1 << 8", options, &value) && value == 128);
    assert(desk_calculate_program("18446744073709551616", options, &value));
    assert(desk_calculate_program("1/0", options, &value));
}

static void convert(void) {
    double value;
    assert(!desk_calculate_convert(32,(struct calc_conversion){4,1,0},&value) && value == 0);
    assert(!desk_calculate_convert(0,(struct calc_conversion){4,0,2},&value) && value == 273.15);
    assert(!desk_calculate_convert(1,(struct calc_conversion){0,4,1},&value) && fabs(value - 25.4) < 1e-14);
    assert(!desk_calculate_convert(1,(struct calc_conversion){11,7,0},&value) && value == 1048576);
    assert(!desk_calculate_convert(value,(struct calc_conversion){11,0,7},&value) && value == 1);
    assert(desk_calculate_convert(0,(struct calc_conversion){12,0,0},&value) && value == 1);
    for (unsigned category = 0; category < desk_conversion_categories(); category++)
        for (unsigned unit = 0; unit < desk_conversion_units(category); unit++) {
            assert(*desk_conversion_unit(category, unit) && *desk_conversion_symbol(category, unit));
            assert(!desk_calculate_convert(1,(struct calc_conversion){category,unit,0},&value));
            assert(!desk_calculate_convert(value,(struct calc_conversion){category,0,unit},&value));
            assert(fabs(value - 1) < 1e-12);
        }
}

int main(void) {
    double x=123;
    assert(!desk_calculate("2 + 3 * (4 - 1)",&x) && x==11);
    assert(!desk_calculate("-3 * -2 + .25 / 2",&x) && x==6.125);
    assert(!desk_calculate("1e3 / 4",&x) && x==250);
    const char *bad[]={"","1/0","(2+3","4 cats","nan","inf","1e309","1e-99999999999","1e308*1e308","2+", "2 3"};
    for(unsigned i=0;i<sizeof(bad)/sizeof(*bad);i++) { x=123;assert(desk_calculate(bad[i],&x) && x==123); }
    char deep[100];memset(deep,'-',99);deep[99]=0;assert(desk_calculate(deep,&x));
    scientific();
    programmer();
    convert();
    puts("calculator: PASS arithmetic, scientific functions, exact programmer arithmetic and all unit categories");
}
