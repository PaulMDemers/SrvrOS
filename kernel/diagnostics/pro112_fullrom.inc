#include "pro112_r11.h"

static struct r11_scratch scratch;
static struct r11_result result;
static struct { unsigned guards, loads; bool wiped; } board;

static bool live_tree(void *context) {
    return controls() && parents(*(const uint64_t *)context) && exact();
}

static bool read_control(void *context,uint32_t *value) {
    if (!live_tree(context)) return false;
    board.guards++;
    *value=fixed_read(SLOT_BASE+0x3190);
    return true;
}

static bool read_shadow(void *context,unsigned offset,uint16_t *value) {
    if (board.loads>=468 || offset!=0x3800+2*(board.loads%234) ||
        board.guards!=1+2*(board.loads/234) || !live_tree(context)) return false;
    *value=shadow_load(SLOT_BASE+offset);
    board.loads++;
    return true;
}

static bool board_identity(uint64_t link) {
    if (!board_profile()) return false;
    struct r11_source source={&link,read_control,read_shadow};
    result=r11_validate(&source,&scratch);
    volatile unsigned char *bytes=(volatile unsigned char *)&scratch;
    unsigned residue=0;
    for (unsigned i=0;i<sizeof scratch;i++) residue|=bytes[i];
    board.wiped=!residue;
    return board.wiped && result.verdict==R11_VALID && result.passes==2 &&
           board.guards==4 && board.loads==468 && live_tree(&link);
}
