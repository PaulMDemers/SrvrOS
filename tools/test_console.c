/* Execute the real console against a guarded, padded RAM framebuffer. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
static bool test_irqs = true, expected_serial_irqs = true;
static uint64_t test_irq_save(void) { uint64_t f=test_irqs ? 512 : 0; test_irqs=false; return f; }
static void test_irq_restore(uint64_t f) { if (f & 512) test_irqs=true; }
#define SRVROS_CONSOLE_TEST_IRQ_SAVE test_irq_save
#define SRVROS_CONSOLE_TEST_IRQ_RESTORE test_irq_restore
#define SRVROS_CONSOLE_HOST_TEST
#include "../kernel/src/console.c"

void scheduler_yield(void) { assert(!"unexpected yield in console fixture"); }
static unsigned damage_calls;
static uint64_t damage_x,damage_y,damage_w,damage_h;
void display_present_damage(uint64_t x,uint64_t y,uint64_t w,uint64_t h) {
    damage_calls++;damage_x=x;damage_y=y;damage_w=w;damage_h=h;
}
static void expect_damage(uint64_t x,uint64_t y,uint64_t w,uint64_t h) {
    assert(damage_calls==1 && damage_x==x && damage_y==y && damage_w==w && damage_h==h);
    damage_calls=0;
}
static uint64_t test_present_owner;
static bool test_present_poisoned;
static unsigned test_present_releases;
static struct limine_framebuffer *test_private_staging;
static struct display_access_token test_private_exclusion;
void display_present_release(uint64_t pid) { if(pid && pid==test_present_owner) { test_present_releases++; if(!test_present_poisoned) test_present_owner=0; } }
bool display_present_can_write(uint64_t pid) { return !test_present_poisoned && (!test_present_owner || pid==test_present_owner); }
bool display_present_can_mute(uint64_t pid) { return display_present_can_write(pid); }
struct limine_framebuffer *display_present_owned_staging(uint64_t pid) {
    assert(!test_irqs);
    return pid && pid == test_present_owner && display_access_pinned(&test_private_exclusion) ?
        test_private_staging : NULL;
}

static char serial_log[65536];
static size_t serial_count, saved_count;
static char saved_log[65536];
static bool inject_record;
static workqueue_fn queued;
static bool queue_full;
void bootlog_putc(char c) { assert(!test_irqs); assert(saved_count < sizeof(saved_log)); saved_log[saved_count++] = c; }
void serial_putc(char c) { if(inject_record) { inject_record=false; console_write("peer record\n"); } assert(test_irqs == expected_serial_irqs); assert(serial_count < sizeof(serial_log)); serial_log[serial_count++] = c; }
bool workqueue_schedule_io_safe(workqueue_fn fn, void *arg) {
    assert(arg == NULL);
    if (queue_full) return false;
    queued = fn;
    return true;
}
static void drain(void) { while (queued) { workqueue_fn fn = queued; queued = NULL; fn(NULL); } }

#define W 83
#define H 71
#define STRIDE 88
static uint32_t storage[STRIDE * H + 2];
static struct limine_framebuffer frame;
static void setup(bool deferred) {
    for (unsigned i = 0; i < sizeof(storage)/sizeof(storage[0]); i++) storage[i] = 0x12345678;
    test_irqs = expected_serial_irqs = true;
    serial_count = saved_count = 0; inject_record=false; queued = NULL; queue_full = false;
    frame = (struct limine_framebuffer){.address=storage+1, .width=W, .height=H, .pitch=STRIDE*4,
        .bpp=32, .memory_model=LIMINE_FRAMEBUFFER_RGB,
        .red_mask_size=8, .red_mask_shift=16, .green_mask_size=8, .green_mask_shift=8, .blue_mask_size=8};
    console_init(&frame);
    assert(columns == 10 && rows == 4);
    if (deferred) console_enable_deferred();
}
static void check_guards(void) {
    assert(storage[0] == 0x12345678 && storage[STRIDE * H + 1] == 0x12345678);
    for (unsigned y = 0; y < H; y++) for (unsigned x = W; x < STRIDE; x++)
        assert(storage[1+y*STRIDE+x] == 0x12345678);
}
static void test_font_and_bytes(void) {
    setup(false);
    assert(console_local_label("Local",5) && !memcmp(cells[0],"Local",5));
    assert(!console_local_label("unsafe\n",7) && !console_local_label(NULL,1));
    assert(!console_local_label("too long",33) && !serial_count && !saved_count);
    check_guards();
    setup(false);
    for (unsigned c = 33; c <= 126; c++) {
        unsigned ink = 0;
        for (unsigned row = 0; row < 7; row++) ink |= srv_font5x7[c-32][row];
        assert(ink != 0);
    }
    for (char c = 'a'; c <= 'z'; c++) assert(memcmp(srv_font5x7[c-32], srv_font5x7[c-'a'+'A'-32],7));
    console_write("aA{}~");
    assert(serial_count == 5 && memcmp(serial_log,"aA{}~",5) == 0);
    assert(memcmp(cells[0],"aA{}~",5) == 0);
    bool different = false;
    for (unsigned y=0;y<16;y++) for(unsigned x=0;x<8;x++) different |= storage[1+y*STRIDE+x] != storage[1+y*STRIDE+x+8];
    assert(different);
    console_write("\x1b[2J\x1b[H" "pPqQgGyY");
    for (unsigned pair = 0; pair < 4; pair++) {
        bool capital_top_ink = false, lowercase_body_ink = false;
        for (unsigned x = 0; x < 8; x++) {
            unsigned offset = 1 + pair * 16 + x;
            for (unsigned y = 1; y < 5; y++) {
                assert(storage[offset + y * STRIDE] == storage[offset]);
                capital_top_ink |= storage[offset + 8 + y * STRIDE] != storage[offset + 8];
            }
            lowercase_body_ink |= storage[offset + 5 * STRIDE] != storage[offset];
        }
        assert(capital_top_ink && lowercase_body_ink);
    }
    console_write("\x1b[2J\x1b[2;3HQ\x1b[1DZ\x1b[K");
    assert(cells[1][2] == 'Z' && cells[1][3] == ' ');
    check_guards();
}
static void test_chunking_and_scroll(void) {
    const char *text = "AaZz{}[]!\n0123456789wrap\rEDIT\x1b[K\nline3\nline4\nline5\bX\tq\x1b[1A\x1b[3Gend";
    uint32_t reference[STRIDE * H + 2];
    setup(false);
    for(size_t i=0;i<strlen(text);i++) console_putc(text[i]);
    memcpy(reference,storage,sizeof(storage));
    setup(true);
    console_write(text);
    assert(stats.scrolls > 0 && queued);
    /* Poison visible pixels: redraw must derive from text, never framebuffer. */
    for(unsigned y=0;y<64;y++) for(unsigned x=0;x<80;x++) storage[1+y*STRIDE+x]=0xdeadbeef;
    for(unsigned row=0;row<rows;row++) dirty_range(row,0,columns);
    drain();
    assert(memcmp(reference,storage,sizeof(storage)) == 0);
    check_guards();
    setup(true);
    for(size_t i=0;i<strlen(text);i+=3) console_write_n(text+i,strlen(text+i)<3?strlen(text+i):3);
    drain(); assert(memcmp(reference,storage,sizeof(storage)) == 0);
    setup(true); queue_full=true; console_write("fallback"); assert(!queued); check_guards();
}
static void test_batch_counters(void) {
    setup(true);
    uint64_t start=stats.presents;
    for(unsigned i=0;i<1000;i++) console_write("hello\n");
    assert(stats.presents == start);
    drain();
    assert(stats.presents == start+1 && stats.scrolls == 997);
    assert(stats.cells_painted < 100); /* Initial screen + one coalesced update. */
    assert(memcmp(cells[2],"hello",5)==0);
    setup(false);
    console_printf("%s %u %x %%", "Aa",(uint64_t)42,(uint64_t)0xab);
    const char *expected="Aa 42 0x00000000000000ab %";
    assert(serial_count == strlen(expected) && !memcmp(serial_log,expected,serial_count));
    assert(stats.presents == 2); /* Initial clear plus one formatted batch. */
}
static void test_formats_and_invalid(void) {
    setup(false);
    console_printf("%d %d %d %d %d %u", (int64_t)0, (int64_t)-42000,
        (int64_t)105000, (int64_t)INT64_MIN, (int64_t)INT64_MAX, (uint64_t)7654321);
    const char *signed_expected="0 -42000 105000 -9223372036854775808 9223372036854775807 7654321";
    assert(serial_count==strlen(signed_expected)&&!memcmp(serial_log,signed_expected,serial_count));
    frame.red_mask_shift=0; frame.blue_mask_shift=16;
    console_init(&frame); console_write("a"); check_guards();
    assert(storage[1] == color(0x0b,0x10,0x1a));
    frame.pitch=1; console_init(&frame); assert(!framebuffer_console_ready);
    console_write("still serial");
}
static void test_present_owner_retirement(void) {
    setup(false);
    test_present_releases = 0;
    console_set_framebuffer_muted_owner(7,true); test_present_owner=7;
    /* Home already muted the console. Both the S3 foreground and the
     * parked workspace used to request silence again, ending the lease. */
    for (unsigned i=0;i<2;i++) {
        console_set_framebuffer_muted(true);
        assert(console_framebuffer_muted_by(7) && test_present_owner==7 && !test_present_releases);
    }
    console_set_framebuffer_muted_owner(8,true); assert(console_framebuffer_muted_by(7));
    console_release_framebuffer_mute_owner(8); assert(console_framebuffer_muted_by(7));
    console_release_framebuffer_mute_owner(7);
    assert(!console_framebuffer_muted() && test_present_releases==1 && !test_present_owner);
    console_set_framebuffer_muted_owner(9,true);test_present_owner=9;test_present_poisoned=true;
    console_release_framebuffer_mute_owner(9);
    assert(console_framebuffer_muted_by(9) && test_present_releases==2);
    test_present_poisoned=false;console_release_framebuffer_mute_owner(9);
    assert(!console_framebuffer_muted());
}
static void test_muted_output(void) {
    setup(true);
    uint32_t before[STRIDE * H + 2];
    console_write("pending");
    memcpy(before, storage, sizeof(before));
    console_set_framebuffer_muted(true);
    drain(); console_write("hidden"); console_clear(); console_flush();
    assert(memcmp(before, storage, sizeof(before)) == 0);
    console_set_framebuffer_muted(false);
    console_write("visible"); drain();
    assert(memcmp(cells[0], "visible", 7) == 0);
    check_guards();
}
static void test_emergency(void) {
    setup(true);
    presenting = true; /* Fatal exception while a presenter is interrupted. */
    console_set_framebuffer_muted(true);
    console_emergency();
    console_clear();
    console_write("Panic aA");
    assert(!presenting && !deferred_output && !framebuffer_console_muted);
    assert(memcmp(cells[0], "Panic aA", 8) == 0);
    check_guards();
}
static void test_serial_irq_state(void) {
    setup(true);
    console_write("Serial waits outside model lock");
    test_irqs = expected_serial_irqs = false;
    console_write("Caller IRQ state preserved");
    assert(!test_irqs);
    test_irqs = expected_serial_irqs = true;
}
static void test_graphics_damage(void) {
    setup(false);damage_calls=0;
    uint32_t source[4*4]={0};
    assert(console_put_pixel(W-1,H-1,0xffffff));expect_damage(W-1,H-1,1,1);
    assert(!console_put_pixel(W,H-1,0) && !console_put_pixel(0,H,0));assert(!damage_calls);
    assert(console_fill_rectangle(W-2,H-3,UINT64_MAX,UINT64_MAX,0));expect_damage(W-2,H-3,2,3);
    assert(console_fill_rectangle(0,0,0,10,0));assert(!damage_calls);
    assert(!console_fill_rectangle(W,0,1,1,0));assert(!damage_calls);
    assert(console_blit_rgb(W-2,H-3,4,4,source,4));expect_damage(W-2,H-3,2,3);
    assert(console_blit_rgb_scaled(W-3,H-3,2,2,source,4,2));expect_damage(W-3,H-3,3,3);
    assert(console_blit_rgb_scaled(1,2,2,2,source,4,1));expect_damage(1,2,2,2);
    assert(!console_blit_rgb(0,0,0,1,source,4));
    assert(!console_blit_rgb(0,0,2,2,NULL,4));
    assert(!console_blit_rgb_scaled(0,0,2,2,source,4,3));
    assert(!console_blit_rgb_scaled(W,0,2,2,source,4,2));assert(!damage_calls);
    check_guards();
}
static void test_scaled_blit(void) {
    setup(false);
    uint32_t source[]={0x112233,0x445566,0xdeadbeef,0x778899,0xaabbcc,0xdeadbeef};
    assert(console_blit_rgb_scaled(3,5,2,2,source,3,2));
    for(unsigned y=0;y<4;y++) for(unsigned x=0;x<4;x++)
        assert(storage[1+(5+y)*STRIDE+3+x]==source[(y/2)*3+x/2]);
    /* Odd clipping must not touch padded pitch or read the unused source column. */
    assert(console_blit_rgb_scaled(W-3,H-3,2,2,source,3,2));
    for(unsigned y=0;y<3;y++) for(unsigned x=0;x<3;x++)
        assert(storage[1+(H-3+y)*STRIDE+W-3+x]==source[(y/2)*3+x/2]);
    check_guards();
    frame.red_mask_shift=0;frame.blue_mask_shift=16;
    assert(console_blit_rgb_scaled(0,0,1,1,source,1,2));
    assert(storage[1]==0x332211 && storage[2]==0x332211 && storage[1+STRIDE]==0x332211);
    assert(console_blit_rgb_scaled(5,5,2,2,source,3,1));
    assert(storage[1+5*STRIDE+5]==0x332211);
    uint32_t before[STRIDE*H+2];memcpy(before,storage,sizeof(before));
    assert(!console_blit_rgb_scaled(0,0,1,1,source,1,0));
    assert(!console_blit_rgb_scaled(0,0,1,1,source,1,3));
    assert(!console_blit_rgb_scaled(UINT64_MAX,0,1,1,source,1,2));
    assert(!console_blit_rgb_scaled(0,0,UINT64_MAX,1,source,UINT64_MAX,2));
    assert(!console_blit_rgb_scaled(0,0,1,UINT64_MAX,source,1,2));
    assert(!console_blit_rgb_scaled(0,0,2,2,source,UINT64_MAX,2));
    assert(!console_blit_rgb_scaled(0,0,2,2,NULL,3,2));
    assert(!memcmp(before,storage,sizeof(before)));check_guards();
}
static void test_saved_record_interleaving(void) {
    char body[701];memset(body,'x',700);body[700]=0;
    setup(true);console_set_framebuffer_muted(true);
    inject_record=true;
    console_printf("owner %s end\n",body);
    char expected[800];int n=snprintf(expected,sizeof(expected),"owner %s end\npeer record\n",body);
    assert(saved_count==(size_t)n && !memcmp(saved_log,expected,saved_count));
    assert(!memcmp(serial_log,"peer record\nowner ",18));
    setup(true);console_set_framebuffer_muted(true);
    char stream[LOG_RECORD_BATCH+17];memset(stream,'z',sizeof(stream));
    inject_record=true;console_write_n(stream,sizeof(stream));
    assert(saved_count==sizeof(stream)+12);
    assert(!memcmp(saved_log,stream,LOG_RECORD_BATCH));
    assert(!memcmp(saved_log+LOG_RECORD_BATCH,"peer record\n",12));
    assert(!memcmp(saved_log+LOG_RECORD_BATCH+12,stream+LOG_RECORD_BATCH,17));
    assert(serial_count==sizeof(stream)+12 && test_irqs);
}
static void test_graphics_framebuffer_routing(void) {
    setup(false);
    uint32_t alternate[120*90]={0};
    struct limine_framebuffer target=frame;
    target.address=alternate;target.width=120;target.height=90;target.pitch=120*4;
    uint32_t old=storage[1];
    console_set_graphics_framebuffer(&target);
    struct console_display_info info; uint64_t w,h,p;
    assert(console_display_info(&info) && info.width==120 && info.height==90);
    assert(console_framebuffer_info(&w,&h,&p) && w==W && h==H && p==STRIDE*4);
    assert(console_put_pixel(119,89,0x123456) && alternate[89*120+119]==0x123456);
    assert(console_fill_rectangle(118,88,2,2,0xabcdef) && alternate[89*120+119]==0xabcdef);
    uint32_t pixel=0x987654;
    assert(console_blit_rgb_scaled(0,0,1,1,&pixel,1,2) && alternate[121]==pixel);
    assert(storage[1]==old);
    console_set_graphics_framebuffer(NULL);
    assert(console_display_info(&info) && info.width==W && info.height==H);
}
static bool checked_record(void *context) {
    unsigned *remaining=context;assert(!test_irqs);
    if(!*remaining)return false;
    --*remaining;return true;
}
static void test_checked_publication(void) {
    setup(false);serial_count=saved_count=0;
    char bytes[LOG_RECORD_BATCH*2+3];memset(bytes,'x',sizeof(bytes));
    unsigned allowed=0;
    assert(console_write_n_checked(bytes,sizeof(bytes),checked_record,&allowed)==0 && !saved_count && !serial_count && test_irqs);
    allowed=1;
    assert(console_write_n_checked(bytes,sizeof(bytes),checked_record,&allowed)==LOG_RECORD_BATCH);
    assert(saved_count==LOG_RECORD_BATCH && serial_count==LOG_RECORD_BATCH && test_irqs);
    for(size_t i=0;i<saved_count;i++)assert(saved_log[i]=='x' && serial_log[i]=='x');
}
static void test_handoff_pause(void) {
    setup(false);
    uint32_t before[STRIDE*H+2];memcpy(before,storage,sizeof(before));
    struct display_access_token t;
    assert(display_access_acquire(123,&t));
    assert(!console_put_pixel(0,0,0xffffff));
    assert(!console_fill_rectangle(0,0,1,1,0xffffff));
    uint32_t pixel=0xffffff;
    assert(!console_blit_rgb(0,0,1,1,&pixel,1));
    assert(!console_blit_rgb_scaled(0,0,1,1,&pixel,1,2));
    console_write("queued while paused");console_clear();console_write("resume");console_emergency();console_flush();
    assert(!memcmp(before,storage,sizeof(before)) && console_damage_pending());
    assert(serial_count && saved_count && !console_sync());
    assert(display_access_release(&t,true));console_flush();
    assert(!console_damage_pending() && !margins_dirty && memcmp(before,storage,sizeof(before)));
    check_guards();
}

static void test_private_staging_gate(void) {
    setup(false);
    uint32_t before[STRIDE*H+2];
    memcpy(before,storage,sizeof(before));
    uint32_t staged[16] = {0};
    struct limine_framebuffer target = frame;
    target.address = staged;
    target.width = target.height = 4;
    target.pitch = 16;
    test_private_staging = &target;
    assert(display_access_acquire(123,&test_private_exclusion));
    assert(display_access_pin(&test_private_exclusion));
    test_present_owner = 7;
    console_set_framebuffer_muted_owner(7,true);
    console_set_framebuffer_muted_owner(8,true);
    assert(console_framebuffer_muted_by(7));
    assert(!console_put_pixel(0,0,0xffffff) && !console_put_pixel_for(8,0,0,0xffffff));
    assert(console_put_pixel_for(7,0,0,0x123456) && staged[0] == 0x123456);
    assert(console_fill_rectangle_for(7,2,0,2,1,0xabcdef) && staged[3] == 0xabcdef);
    uint32_t pixel = 0x987654;
    assert(console_blit_rgb_scaled_for(7,0,2,1,1,&pixel,1,2) && staged[13] == pixel);
    assert(console_blit_rgb_scaled_for(7,3,3,1,1,&pixel,1,1) && staged[15] == pixel);
    assert(!console_fill_rectangle_for(8,0,0,4,4,0) && staged[0] == 0x123456);
    uint32_t ram[11*264]={0}, source[10*259]={0};
    target.address=ram;target.width=260;target.height=11;target.pitch=264*4;
    damage_calls=0;
    source[7*259+127]=0x80abcdef;
    assert(console_blit_rgb_scaled_for(7,1,1,259,10,source,259,1));
    expect_damage(128,8,128,3);
    assert(ram[8*264+128]==0x80abcdef);
    assert(console_blit_rgb_scaled_for(7,1,1,259,10,source,259,1) && !damage_calls);
    source[9*259+258]=1;
    assert(console_blit_rgb_scaled_for(7,1,1,259,10,source,259,1));
    expect_damage(256,8,4,3);
    assert(ram[10*264+259]==1 && !ram[10*264+260]);
    source[126]=42;
    assert(console_blit_rgb_scaled_for(7,1,1,259,10,source,259,1));
    expect_damage(1,1,127,7);
    assert(ram[264+127]==42);
    console_write("paused during private staging");
    console_release_framebuffer_mute_owner(7);
    assert(!console_framebuffer_muted() && !console_sync() && test_irqs);
    assert(!console_put_pixel_for(7,0,0,0xffffff));
    assert(!memcmp(before,storage,sizeof(before)));
    assert(display_access_unpin(&test_private_exclusion));
    assert(display_access_release(&test_private_exclusion,true));
    test_private_staging = NULL;
}
static void test_scaled_text(void) {
    /* Native-panel geometry, deliberately odd margins and padded scanlines. */
    const unsigned width=2887,height=1807,stride=2896;
    size_t count=(size_t)stride*height;
    uint32_t *pixels=malloc((count+2)*sizeof *pixels);assert(pixels);
    struct limine_framebuffer large=frame;
    large.address=pixels+1;large.width=width;large.height=height;large.pitch=stride*4;
    for(unsigned scale=1;scale<=3;scale++){
        for(size_t i=0;i<count+2;i++)pixels[i]=0x12345678;
        serial_count=saved_count=0;queued=NULL;
        console_init_scaled(&large,scale);
        assert(framebuffer_console_ready && text_scale==scale);
        assert(columns==width/(8*scale) && rows==height/(16*scale));
        assert(columns*text_width()<=sizeof scanline/sizeof *scanline);
        console_enable_deferred();console_write("Codes: site=7 phase=8 reason=4 child_status=0\n");drain();
        for(unsigned y=0;y<16*scale;y++)for(unsigned x=0;x<8*scale;x++)
            assert(pixels[1+(size_t)y*stride+x]==glyph_cache['C'-SRV_FONT_FIRST][y/scale][x/scale]);
        for(uint64_t n=0;n<rows+2;n++)console_write("scroll\n");
        drain();
        assert(stats.scrolls>0 && !memcmp(cells[rows-2],"scroll",6));
        console_write("\x1b[2J\x1b[2;3HQ\x1b[K");drain();assert(cells[1][2]=='Q');
        assert(console_put_pixel(width-1,height-1,0xabcdef));
        assert(pixels[1+(size_t)(height-1)*stride+width-1]==rgb_color(0xabcdef));
        const char *preview=getenv("SRVROS_CONSOLE_PREVIEW"),*panel=getenv("SRVROS_CONSOLE_PANEL");
        if(scale==3 && preview && panel){
            FILE *input=fopen(panel,"rb");assert(input);char text[4096];
            size_t n=fread(text,1,sizeof text-1,input);assert(n && !ferror(input) && feof(input));fclose(input);text[n]=0;
            console_clear();console_write(text);drain();
            FILE *image=fopen(preview,"wb");assert(image);fprintf(image,"P6\n%u %u\n255\n",width,height);
            for(unsigned y=0;y<height;y++)for(unsigned x=0;x<width;x++){
                uint32_t rgb=pixels[1+(size_t)y*stride+x];
                unsigned char color_bytes[3]={(unsigned char)(rgb>>16),(unsigned char)(rgb>>8),(unsigned char)rgb};
                assert(fwrite(color_bytes,1,3,image)==3);
            }
            assert(!fclose(image));
        }
        assert(pixels[0]==0x12345678 && pixels[count+1]==0x12345678);
        for(unsigned y=0;y<height;y++)for(unsigned x=width;x<stride;x++)
            assert(pixels[1+(size_t)y*stride+x]==0x12345678);
    }
    /* Very wide/tall framebuffers still use the original fixed text viewport. */
    large.width=5003;large.height=160;large.pitch=5008*4;
    pixels=realloc(pixels,((size_t)5008*160+2)*sizeof *pixels);assert(pixels);large.address=pixels+1;
    console_init_scaled(&large,3);assert(columns==170 && rows==3 && columns*text_width()<=4096);
    large.width=49;large.height=4507;large.pitch=56*4;
    pixels=realloc(pixels,((size_t)56*4507+2)*sizeof *pixels);assert(pixels);large.address=pixels+1;
    console_init_scaled(&large,3);assert(columns==2 && rows==85 && rows*text_height()<=4096);
    large.width=width;large.height=height;console_init_scaled(&large,0);assert(!framebuffer_console_ready);
    console_init_scaled(&large,4);assert(!framebuffer_console_ready);
    console_init_scaled(&large,UINT64_MAX);assert(!framebuffer_console_ready);
    free(pixels);setup(false);assert(text_scale==1);check_guards();
}
int main(void) {
    test_handoff_pause();
    test_private_staging_gate();
    setup(false);test_scaled_text();
    test_checked_publication();
    test_graphics_framebuffer_routing();
    test_saved_record_interleaving();
    test_graphics_damage();
    test_scaled_blit();
    test_serial_irq_state();
    test_font_and_bytes(); test_chunking_and_scroll(); test_batch_counters(); test_formats_and_invalid(); test_emergency(); test_muted_output(); test_present_owner_retirement();
    puts("console-host-test: PASS (95 glyphs, mixed case, ANSI, chunking, scroll, coalescing, guards, formats)");
    return 0;
}
