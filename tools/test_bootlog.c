#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_BOOTLOG_HOST_TEST
#include "../kernel/src/bootlog.c"
static char saved[BOOTLOG_CAL5_CAPTURE_CAPACITY];
static uint64_t saved_size;
void console_putc(char c) { bootlog_putc(c); }
bool exfat_write_file(const char *p,const uint8_t *data,uint64_t count) {
    (void)p;assert(count<=sizeof(saved));memcpy(saved,data,count);saved_size=count;return true;
}
static void reset(void) {
    write_index=bytes_recorded=total_bytes=0;ring_capacity=BOOTLOG_DEFAULT_CAPACITY;suppress_recording=false;oldest_is_line_start=true;
}
static void append(unsigned start,unsigned end) { for(unsigned i=start;i<end;i++)bootlog_putc('a'+i%26); }
static void check(unsigned total,unsigned retained) {
    static char out[BOOTLOG_CAL5_CAPTURE_CAPACITY];uint64_t seq;
    assert(bootlog_snapshot(out,sizeof(out),&seq)==retained && seq==total && bootlog_size()==retained);
    for(unsigned i=0;i<retained;i++)assert(out[i]==(char)('a'+(total-retained+i)%26));
    assert(bootlog_persist("/test") && saved_size==retained && !memcmp(saved,out,retained));
    assert(bootlog_snapshot(out,12,&seq)==12 && seq==total);
    for(unsigned i=0;i<12;i++)assert(out[i]==(char)('a'+(total-12+i)%26));
    bootlog_dump(12);assert(bootlog_total()==total);
}
#define BOOTLOG_CAPACITY (SRVROS_BOOTLOG_CAPACITY>BOOTLOG_DEFAULT_CAPACITY ? BOOTLOG_CAPTURE_CAPACITY : BOOTLOG_DEFAULT_CAPACITY)
static char stream[BOOTLOG_CAPACITY*3+23],framed[BOOTLOG_CAPACITY],raw[BOOTLOG_CAPACITY];
static void check_lines(uint64_t length,uint64_t capacity) {
    ring_capacity=BOOTLOG_CAPACITY;
    write_index=bytes_recorded=total_bytes=0;suppress_recording=false;oldest_is_line_start=true;
    for(uint64_t i=0;i<length;i++)bootlog_putc(stream[i]);
    uint64_t count=length<BOOTLOG_CAPACITY?length:BOOTLOG_CAPACITY;
    if(count>capacity)count=capacity;
    uint64_t start=length-count;
    assert(bootlog_snapshot(raw,capacity,NULL)==count && !memcmp(raw,stream+start,count));
    if(start && stream[start-1]!='\n')while(start<length && stream[start++]!='\n'){}
    uint64_t total=0,actual=bootlog_snapshot_lines(framed,capacity,&total);
    assert(total==length && actual==length-start && !memcmp(framed,stream+start,actual));
    assert(bootlog_total()==length && bootlog_size()==(length<BOOTLOG_CAPACITY?length:BOOTLOG_CAPACITY));
}
int main(void) {
#if defined(SRVROS_INTEL_COMMAND_OWNERSHIP) || defined(SRVROS_INTEL_GT_BOOTSTRAP_NATIVE)
    assert(SRVROS_BOOTLOG_CAPACITY==98304 && ring_capacity==131072);
    append(0,140000);check(140000,131072);reset();
#else
    assert(BOOTLOG_CAPACITY==65536);
#endif
    char out[12];uint64_t total;
    assert(!bootlog_snapshot(out,sizeof(out),&total) && !total);
    append(0,70000);check(70000,65536);assert(!bootlog_extend_capture());check(70000,65536);
    assert(!bootlog_snapshot(NULL,0,&total) && total==70000);
    suppress_recording=true;bootlog_putc('!');assert(bootlog_total()==70000);
    reset();
    const char *line="intel-gt-summary: v=1 complete=1\n";
    for(unsigned i=0;i<sizeof(stream);i++)stream[i]=line[i%strlen(line)];
    const uint64_t lengths[]={0,1,30,70000,BOOTLOG_CAPACITY-1,BOOTLOG_CAPACITY,BOOTLOG_CAPACITY+1,BOOTLOG_CAPACITY*2+11,sizeof(stream)};
    const uint64_t capacities[]={1,3,17,64,SRVROS_BOOTLOG_CAPACITY};
    for(unsigned i=0;i<sizeof(lengths)/sizeof(lengths[0]);i++)for(unsigned j=0;j<sizeof(capacities)/sizeof(capacities[0]);j++)check_lines(lengths[i],capacities[j]);
    for(unsigned i=1;i<512;i++)check_lines(sizeof(stream),i);
    for(unsigned i=0;i<sizeof(stream);i++)stream[i]="abc\n"[i%4];
    check_lines(BOOTLOG_CAPACITY+4,BOOTLOG_CAPACITY); /* exact boundary keeps first complete line */
    check_lines(BOOTLOG_CAPACITY+1,BOOTLOG_CAPACITY);
    memset(stream,'x',sizeof(stream));check_lines(sizeof(stream),BOOTLOG_CAPACITY);
    assert(!bootlog_snapshot_lines(NULL,0,&total) && total==sizeof(stream));
    puts("bootlog-lines: PASS multi-wrap/exact-boundary/partial-line tails, small capacities and unchanged raw snapshots");
    puts("bootlog: PASS bounded ring wrap, chronological tail, total sequence and suppressed replay");
    /* Extend before, immediately before, and exactly at the old boundary. */
    const unsigned points[]={0,1234,65535,65536};
    for(unsigned i=0;i<sizeof(points)/sizeof(points[0]);i++) {
        reset();append(0,points[i]);assert(bootlog_extend_capture());assert(bootlog_extend_capture());
        append(points[i],131072);check(131072,131072);assert(bootlog_extend_capture());
        append(131072,200000);check(200000,131072);assert(!bootlog_extend_capture());
    }
    reset();append(0,65537);assert(!bootlog_extend_capture());check(65537,65536);
    const unsigned large_points[]={0,65536,131071,131072};
    for(unsigned i=0;i<sizeof(large_points)/sizeof(large_points[0]);i++){
        reset();assert(bootlog_extend_capture());append(0,large_points[i]);
        assert(bootlog_extend_capture_to(BOOTLOG_LARGE_CAPTURE_CAPACITY));assert(bootlog_extend_capture());
        append(large_points[i],262144);check(262144,262144);
        append(262144,300000);check(300000,262144);assert(!bootlog_extend_capture_to(BOOTLOG_LARGE_CAPTURE_CAPACITY));
    }
    reset();append(0,65536);assert(!bootlog_extend_capture_to(65536) && !bootlog_extend_capture_to(262145));check(65536,65536);
    assert(bootlog_extend_capture_to(262144));append(65536,262144);check(262144,262144);
    reset();assert(bootlog_extend_capture());append(0,131073);assert(!bootlog_extend_capture_to(262144));check(131073,131072);
    const unsigned full_points[]={0,65536,131072,262143,262144};
    for(unsigned i=0;i<sizeof(full_points)/sizeof(full_points[0]);i++){
        reset();assert(bootlog_extend_capture_to(262144));append(0,full_points[i]);assert(bootlog_extend_capture_to(524288));
        append(full_points[i],524288);check(524288,524288);append(524288,600000);check(600000,524288);assert(!bootlog_extend_capture_to(524288));
    }
    reset();assert(bootlog_extend_capture_to(262144));append(0,262145);assert(!bootlog_extend_capture_to(524288));check(262145,262144);
    reset();assert(!bootlog_extend_capture_to(524289));
    const unsigned extended_points[]={0,65536,131072,262144,524287,524288};
    for(unsigned i=0;i<sizeof(extended_points)/sizeof(extended_points[0]);i++){
        reset();assert(bootlog_extend_capture_to(524288));append(0,extended_points[i]);assert(bootlog_extend_capture_to(1048576));
        append(extended_points[i],1048576);check(1048576,1048576);append(1048576,1100000);check(1100000,1048576);assert(!bootlog_extend_capture_to(1048576));
    }
    reset();assert(bootlog_extend_capture_to(524288));append(0,524289);assert(!bootlog_extend_capture_to(1048576));check(524289,524288);
    reset();assert(!bootlog_extend_capture_to(1048577));
    const unsigned radio_points[]={0,65536,524288,1048576};
    for(unsigned i=0;i<4;i++){
        reset();assert(bootlog_extend_capture_to(1048576));append(0,radio_points[i]);assert(bootlog_extend_capture_to(2097152));
        append(radio_points[i],2097152);check(2097152,2097152);append(2097152,2200000);check(2200000,2097152);assert(!bootlog_extend_capture_to(2097152));
    }
    reset();assert(bootlog_extend_capture_to(2097152));append(0,2097152);
    assert(bootlog_extend_capture_to(4194304));append(2097152,4194304);check(4194304,4194304);
    append(4194304,4194305);check(4194305,4194304);assert(!bootlog_extend_capture_to(4194304));
    reset();assert(bootlog_extend_capture_to(2097152));append(0,2097153);
    assert(!bootlog_extend_capture_to(4194304));check(2097153,2097152);
    reset();assert(bootlog_extend_capture_to(1048576));append(0,1048577);assert(!bootlog_extend_capture_to(2097152));check(1048577,1048576);
    reset();assert(!bootlog_extend_capture_to(2097153));
    puts("bootlog: PASS ordinary/extended boundaries, complete persistence, wrap ordering, lost-prefix refusal and suppressed replay");
}
