/* Run the terminal observer's real panel gate with a counting console. */
static bool early_returned,blocked,muted,stall;
static unsigned paints,attached;
static struct limine_framebuffer *panel;
static struct response { struct limine_framebuffer **framebuffers; } response={&panel};
static struct {struct response *response;} framebuffer_request={&response};
static bool intel_observation_clean(void){return true;}
static bool display_access_allowed(void){return !blocked;}
static bool display_present_handoff_idle(void){return true;}
static bool intel_gt_wake_retained(void){return false;}
static bool intel_display_hda_owner_retained(void){return false;}
void console_init_scaled(struct limine_framebuffer *fb,uint64_t scale){
    assert(early_returned && !blocked && fb==panel && scale==2);
    attached++;
}
void console_get_size(uint64_t *cols,uint64_t *rows){*cols=85;*rows=24;}
void console_get_stats(struct console_stats *s){s->cells_painted=paints;}
void console_set_framebuffer_muted(bool value){muted=value;}
void console_flush(void){
    assert(early_returned && !blocked && !muted && attached && edges!=1);
    if(!stall)paints++;
}
#include "../kernel/src/drivers/air71_audio_panel.inc"
static void test_audio_begin(void){
    early_returned=audio_panel_ready=stall=false;
    attached=paints=0;
    assert(!air71_audio_begin() && !attached);
    early_returned=blocked=true;
    assert(!air71_audio_begin() && !attached);
    blocked=false;
    assert(air71_audio_begin() && attached==1 && paints==1 && muted);
    assert(!air71_audio_begin());
    assert(air71_audio_step("Audio 81  Checking codec, routes and controller restart\n"));
    stall=mode==77;
}
