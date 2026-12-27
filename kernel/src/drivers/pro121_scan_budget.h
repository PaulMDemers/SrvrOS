#pragma once
enum { LAUNCH_US=10000, LAUNCH_TRIES=8 };
/* Keep the original reservation on already qualified sizes. */
enum {
    LAUNCH_ROWS=832, LAUNCH_PIXELS=960000, LAUNCH_ORDER=1650,
    LARGE_ROWS=912, LARGE_PIXELS=1150000, LARGE_ORDER=1800,
    EXTREME_ROWS=1040, EXTREME_PIXELS=1600000, EXTREME_ORDER=2400,
    FOURTH_ROWS=1056, FOURTH_PIXELS=1850000, FOURTH_ORDER=3000
};
static unsigned launch_budget(unsigned w,unsigned h) {
    if(h<=LAUNCH_ROWS && w*h<=LAUNCH_PIXELS)return LAUNCH_ORDER;
    if(h<=LARGE_ROWS && w*h<=LARGE_PIXELS)return LARGE_ORDER;
    if(h<=EXTREME_ROWS && w*h<=EXTREME_PIXELS)return EXTREME_ORDER;
    if(h<=FOURTH_ROWS && w*h<=FOURTH_PIXELS)return FOURTH_ORDER;
    return 0;
}
/* Reserve through ordering, setup, and one line of quantization at the
 * shortest modeled line period. Keep eight more lines at each edge.
 * Some phases of taller updates exceed LAUNCH_US. Fall back promptly. */
static unsigned launch_delay(unsigned y,unsigned height,unsigned line,unsigned budget) {
    unsigned reserve=1+((budget+20)*537000+5440*998-1)/(5440*998);
    unsigned open=y+height+8;
    unsigned available=(y+1646-line)%1646;
    if((line<y || line>=open) && available>=reserve+8)return 0;
    unsigned lines=(open+1646-line)%1646;
    return ((lines+1)*5440ull*1002+536999)/537000;
}
