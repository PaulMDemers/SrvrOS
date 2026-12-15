#include <srvros/mt76_bringup.h>

#define EFUSE_CTRL 0x24u
#define EFUSE_DATA 0x28u
#define EFUSE_KICK (1u << 30)
#define EFUSE_ADDRESS (0x3ffu << 16)
#define EFUSE_MODE (3u << 6)
#define EFUSE_POLL_BUDGET 1024u

static void clear_capture(struct mt76_efuse_capture *out) {
    for (size_t i = 0; i < sizeof out->bytes; ++i) out->bytes[i] = 0;
    out->unmapped_blocks = 0;
}

enum mt76_capture_status mt76_capture_efuse(const struct mt76_register_io *io,
    const struct mt76_identity *identity, struct mt76_efuse_capture *out) {
    if (!out) return MT76_CAPTURE_REFUSED;
    clear_capture(out);
    if (!io || !io->read || !io->write || !io->delay || !identity ||
        identity->asic != 0x76100002 || identity->mac != 0x76502000) return MT76_CAPTURE_REFUSED;
    enum mt76_capture_status failure = MT76_CAPTURE_IO;
    unsigned budget = EFUSE_POLL_BUDGET;
    bool any_data = false;
    for (unsigned block = 0; block < MT76_EFUSE_BYTES/16; ++block) {
        if (!budget) { failure = MT76_CAPTURE_TIMEOUT; goto fail; }
        uint32_t value;
        if (!io->read(io->context, EFUSE_CTRL, &value)) goto fail;
        if (value & EFUSE_KICK) { failure = MT76_CAPTURE_BUSY; goto fail; }
        /* Preserve timing/selection, remove previous address and all mode bits.
         * Mode zero requests a logical read; never generate programming modes. */
        value = (value & ~(EFUSE_ADDRESS | EFUSE_MODE)) | (block*16u << 16) | EFUSE_KICK;
        if (!io->write(io->context, EFUSE_CTRL, value)) goto fail;
        for (;;) {
            if (!budget) { failure = MT76_CAPTURE_TIMEOUT; goto fail; }
            --budget;
            if (!io->read(io->context, EFUSE_CTRL, &value)) goto fail;
            if (!(value & EFUSE_KICK)) break;
            if (!io->delay(io->context, 1000)) { failure = MT76_CAPTURE_CANCELLED; goto fail; }
        }
        if (!io->delay(io->context, 2)) { failure = MT76_CAPTURE_CANCELLED; goto fail; }
        if (!io->read(io->context, EFUSE_CTRL, &value)) goto fail;
        if (value & EFUSE_KICK) { failure = MT76_CAPTURE_BUSY; goto fail; }
        if ((value & 63u) == 63u) {
            out->unmapped_blocks |= 1u << block;
            for (unsigned i = 0; i < 16; ++i) out->bytes[block*16+i] = 0xff;
            continue;
        }
        for (unsigned word = 0; word < 4; ++word) {
            if (!io->read(io->context, EFUSE_DATA+word*4, &value)) goto fail;
            for (unsigned byte = 0; byte < 4; ++byte) {
                uint8_t v = (uint8_t)(value >> (byte*8));
                out->bytes[block*16+word*4+byte] = v;
                if (v != 0xff && v != 0) any_data = true;
            }
        }
    }
    if (!any_data) { failure = MT76_CAPTURE_EMPTY; goto fail; }
    return MT76_CAPTURE_OK;
fail:
    clear_capture(out);
    return failure;
}

/* Software profile3 selects logical30/d0; hardware EFUSE_MODE stays0. */
static bool efuse_read_command(uint32_t previous,unsigned block,unsigned profile,uint32_t *command){
    if(!command || profile>4 || block>=((profile==1 || profile==4)?1u:2u) || previous==UINT32_MAX || (previous&EFUSE_KICK))return false;
    *command=(previous&~(EFUSE_ADDRESS|EFUSE_MODE))|((profile==1?0:profile==4?0x40u:profile==3?(block?0xd0u:0x30u):(profile==2?0x20u:0x1e0u)+16u*block)<<16)|(profile?0:1u<<6)|EFUSE_KICK;
    return true;
}
bool mt76_efuse_map_command(uint32_t previous,unsigned block,uint32_t *command){return efuse_read_command(previous,block,0,command);}
bool mt76_mac_header_command(uint32_t previous,uint32_t *command){return efuse_read_command(previous,0,1,command);}
/* Phases: guards, initial control, command, poll, busy delay, settle,
 * completion control, four data words, final guards, done. */
static bool efuse_begin(struct mt76_efuse_map_gate *g,unsigned profile,bool write,uint32_t address,uint32_t value){
    if(!g || g->failed)return false;
    unsigned p=g->phase;uint32_t a=p==0 || p==13?0x1004:p==1 || p==14?0x2000:p==2?0x208:p>=9 && p<=12?0x28+(p-9)*4:0x24;
    if(g->pending || g->block>=((profile==1 || profile==4)?1u:2u) || p>14 || p==6 || p==7 || write!=(p==4) || address!=a ||
       (p==5 && g->polls>=1024) || (write && (!efuse_read_command(g->control,g->block,profile,&g->command) || value!=g->command))){g->failed=true;return false;}
    g->pending=true;g->submitted++;if(p==5)g->polls++;return true;
}
static bool efuse_finish(struct mt76_efuse_map_gate *g,unsigned profile,bool ok,uint32_t v){
    if(!g || g->failed)return false;
    if(!g->pending || !ok || g->block>=((profile==1 || profile==4)?1u:2u)){g->failed=true;return false;}
    g->pending=false;unsigned p=g->phase,b=g->block;
    if(p==0 || p==13){g->mac[b*2+(p==13)]=v;if(v)goto fail;}
    else if(p==1 || p==14){g->core[b*2+(p==14)]=v;if(v!=0xf000f200)goto fail;}
    else if(p==2){g->dma[b]=v;if(v&15)goto fail;}
    else if(p==3){g->control=v;if(!efuse_read_command(v,b,profile,&g->command))goto fail;}
    else if(p==5){if(v==UINT32_MAX)goto fail;g->phase=v&EFUSE_KICK?6:7;return true;}
    else if(p==8){if(v==UINT32_MAX || v&EFUSE_KICK || (v&EFUSE_MODE)!=(profile?0:1u<<6) ||
        (v&EFUSE_ADDRESS)!=(g->command&EFUSE_ADDRESS) || (v&63)==63)goto fail;}
    if(p==14){g->block++;g->phase=g->block==((profile==1 || profile==4)?1u:2u)?15:0;}else g->phase++;
    return true;
fail:g->failed=true;return false;
}
bool mt76_efuse_map_begin(struct mt76_efuse_map_gate *g,bool w,uint32_t a,uint32_t v){return efuse_begin(g,0,w,a,v);}
bool mt76_mac_header_begin(struct mt76_efuse_map_gate *g,bool w,uint32_t a,uint32_t v){return efuse_begin(g,1,w,a,v);}
bool mt76_efuse_map_finish(struct mt76_efuse_map_gate *g,bool ok,uint32_t v){return efuse_finish(g,0,ok,v);}
bool mt76_mac_header_finish(struct mt76_efuse_map_gate *g,bool ok,uint32_t v){return efuse_finish(g,1,ok,v);}
bool mt76_ant_fields_command(uint32_t previous,unsigned block,uint32_t *command){return efuse_read_command(previous,block,2,command);}
bool mt76_ant_fields_begin(struct mt76_efuse_map_gate *g,bool w,uint32_t a,uint32_t v){return efuse_begin(g,2,w,a,v);}
bool mt76_ant_fields_finish(struct mt76_efuse_map_gate *g,bool ok,uint32_t v){return efuse_finish(g,2,ok,v);}
bool mt76_efuse_map_delay(struct mt76_efuse_map_gate *g,uint32_t us){
    if(!g || g->failed)return false;
    if(g->pending || !((g->phase==6 && us==1000) || (g->phase==7 && us==2))){g->failed=true;return false;}
    g->phase=g->phase==6?5:8;return true;
}
bool mt76_efuse_map_analyze(const uint8_t *bytes,size_t length,struct mt76_efuse_map *s){
    if(!bytes || length!=32 || !s)return false;
    s->zero_count=s->first_zero=s->last_zero=s->free_span=s->reference_used=0;s->valid=false;
    bool meaningful=false;
    for(unsigned i=0;i<29;i++){
        if(bytes[i]!=0 && bytes[i]!=0xff)meaningful=true;
        if(!bytes[i]){if(!s->zero_count)s->first_zero=0x1e0+i;s->last_zero=0x1e0+i;s->zero_count++;}
    }
    /* Match upstream span arithmetic, including no-zero => span1. This is
     * not a count of actual used entries. Padding bytes29..31 are excluded. */
    s->free_span=s->last_zero-s->first_zero+1;
    s->reference_used=29-s->free_span;
    /* Reject unavailable/all-ff evidence even though span arithmetic alone
     * would pass it. A native refusal must remain visible, not relaxed. */
    s->valid=meaningful && s->reference_used>=5;
    return s->valid;
}
enum mt76_capture_status mt76_capture_efuse_map(const struct mt76_efuse_map_io *io,
    const struct mt76_identity *identity,struct mt76_efuse_map *s){
    if(!s || s->attempted || !io || !io->authorize || !io->registers.read || !io->registers.write ||
       !io->registers.delay || !identity || identity->asic!=0x76100002 || identity->mac!=0x76502000)return MT76_CAPTURE_REFUSED;
    *s=(struct mt76_efuse_map){.attempted=true};uint8_t data[32]={0};enum mt76_capture_status result=MT76_CAPTURE_IO;
    const struct mt76_register_io *r=&io->registers;uint32_t v,command;
#define MAP_AUTH() do{if(!io->authorize(r->context)){result=MT76_CAPTURE_CANCELLED;goto done;}}while(0)
#define MAP_READ(a) do{MAP_AUTH();if(!r->read(r->context,(a),&v))goto done;s->reads++;}while(0)
#define MAP_GUARDS() do{MAP_READ(0x1004);if(v){result=MT76_CAPTURE_BUSY;goto done;}MAP_READ(0x2000);if(v!=0xf000f200){result=MT76_CAPTURE_BUSY;goto done;}}while(0)
    for(unsigned block=0;block<2;block++){
        MAP_GUARDS();MAP_READ(0x208);if(v&15){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(!mt76_efuse_map_command(v,block,&command)){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_AUTH();if(!r->write(r->context,EFUSE_CTRL,command))goto done;s->writes++;
        for(;;){
            if(s->polls==EFUSE_POLL_BUDGET){result=MT76_CAPTURE_TIMEOUT;goto done;}
            s->polls++;MAP_READ(EFUSE_CTRL);if(v==UINT32_MAX){result=MT76_CAPTURE_BUSY;goto done;}if(!(v&EFUSE_KICK))break;
            MAP_AUTH();if(!r->delay(r->context,1000)){result=MT76_CAPTURE_CANCELLED;goto done;}
        }
        MAP_AUTH();if(!r->delay(r->context,2)){result=MT76_CAPTURE_CANCELLED;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(v==UINT32_MAX || v&EFUSE_KICK || (v&EFUSE_MODE)!=(1u<<6) || (v&EFUSE_ADDRESS)!=(command&EFUSE_ADDRESS)){
            result=MT76_CAPTURE_BUSY;goto done;
        }
        if((v&63)==63){result=MT76_CAPTURE_EMPTY;goto done;}
        for(unsigned word=0;word<4;word++){MAP_READ(EFUSE_DATA+word*4);for(unsigned byte=0;byte<4;byte++)data[block*16+word*4+byte]=(uint8_t)(v>>(8*byte));}
        MAP_GUARDS();s->blocks++;
    }
    MAP_AUTH();s->complete=true;
    result=mt76_efuse_map_analyze(data,sizeof data,s)?MT76_CAPTURE_OK:MT76_CAPTURE_EMPTY;
done:
    for(unsigned i=0;i<sizeof data;i++)((volatile uint8_t *)data)[i]=0;
    return result;
#undef MAP_AUTH
#undef MAP_READ
#undef MAP_GUARDS
}

enum mt76_capture_status mt76_capture_mac_header(const struct mt76_efuse_map_io *io,
    const struct mt76_identity *identity,struct mt76_mac_header_result *s,uint8_t output[16]){
    if(!output)return MT76_CAPTURE_REFUSED;
    for(unsigned i=0;i<16;i++)output[i]=0;
    if(!s || s->attempted || !io || !io->authorize || !io->registers.read || !io->registers.write ||
       !io->registers.delay || !identity || identity->asic!=0x76100002 || identity->mac!=0x76502000)return MT76_CAPTURE_REFUSED;
    *s=(struct mt76_mac_header_result){.attempted=true};uint8_t data[16]={0};enum mt76_capture_status result=MT76_CAPTURE_IO;
    const struct mt76_register_io *r=&io->registers;uint32_t v,command;
#define MAP_AUTH() do{if(!io->authorize(r->context)){result=MT76_CAPTURE_CANCELLED;goto done;}}while(0)
#define MAP_READ(a) do{MAP_AUTH();if(!r->read(r->context,(a),&v))goto done;s->reads++;}while(0)
#define MAP_GUARDS() do{MAP_READ(0x1004);if(v){result=MT76_CAPTURE_BUSY;goto done;}MAP_READ(0x2000);if(v!=0xf000f200){result=MT76_CAPTURE_BUSY;goto done;}}while(0)
    for(unsigned block=0;block<1;block++){
        MAP_GUARDS();MAP_READ(0x208);if(v&15){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(!mt76_mac_header_command(v,&command)){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_AUTH();if(!r->write(r->context,EFUSE_CTRL,command))goto done;s->writes++;
        for(;;){
            if(s->polls==EFUSE_POLL_BUDGET){result=MT76_CAPTURE_TIMEOUT;goto done;}
            s->polls++;MAP_READ(EFUSE_CTRL);if(v==UINT32_MAX){result=MT76_CAPTURE_BUSY;goto done;}if(!(v&EFUSE_KICK))break;
            MAP_AUTH();if(!r->delay(r->context,1000)){result=MT76_CAPTURE_CANCELLED;goto done;}
        }
        MAP_AUTH();if(!r->delay(r->context,2)){result=MT76_CAPTURE_CANCELLED;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(v==UINT32_MAX || v&EFUSE_KICK || (v&EFUSE_MODE)!=0 || (v&EFUSE_ADDRESS)!=(command&EFUSE_ADDRESS)){
            result=MT76_CAPTURE_BUSY;goto done;
        }
        if((v&63)==63){result=MT76_CAPTURE_EMPTY;goto done;}
        for(unsigned word=0;word<4;word++){MAP_READ(EFUSE_DATA+word*4);for(unsigned byte=0;byte<4;byte++)data[block*16+word*4+byte]=(uint8_t)(v>>(8*byte));}
        MAP_GUARDS();s->blocks++;
    }
    MAP_AUTH();s->complete=true;
    s->valid=mt76_mac_address_header_valid(data,sizeof data);
    result=s->valid?MT76_CAPTURE_OK:MT76_CAPTURE_REFUSED;
    if(s->valid)for(unsigned i=0;i<16;i++)output[i]=data[i];
done:
    for(unsigned i=0;i<sizeof data;i++)((volatile uint8_t *)data)[i]=0;
    return result;
#undef MAP_AUTH
#undef MAP_READ
#undef MAP_GUARDS
}

bool mt76_mac_address_header_valid(const uint8_t *h,size_t size){
    if(!h || size!=16 || h[0]!=0x10 || h[1]!=0x76 || h[2]!=1 || h[3]!=2 || (h[4]&1))return false;
    uint8_t any=0;for(unsigned i=4;i<10;i++)any|=h[i];return any!=0;
}
bool mt76_mac_address_target(unsigned target,const uint8_t *h,size_t size,uint32_t previous,uint32_t *address,uint32_t *value){
    if(!address || !value || target>=20 || !mt76_mac_address_header_valid(h,size))return false;
    uint32_t low=(uint32_t)h[4]|(uint32_t)h[5]<<8|(uint32_t)h[6]<<16|(uint32_t)h[7]<<24;
    uint32_t high=(uint32_t)h[8]|(uint32_t)h[9]<<8;
    if(target<4){*address=0x1008+4*target;*value=target==0 || target==2?low:high|(target==1?0xff0000:0x3f0000);}
    else {*address=0x1090+4*(target-4);*value=target&1?previous&0xffff0000:0;}
    return true;
}
bool mt76_mac_address_begin(struct mt76_mac_address_gate *g,const uint8_t h[16],unsigned op,bool write,uint32_t address,uint32_t value){
    if(!g || g->failed)return false;
    uint32_t a,expected;unsigned step=op%8;
    if(g->pending || op>=160 || g->operations!=op || g->submitted!=op ||
       !mt76_mac_address_target(op/8,h,16,g->previous,&a,&expected))goto fail;
    if(step==0 || step==6)a=0x1004;else if(step==1 || step==7)a=0x2000;else if(step==2)a=0x208;
    if(address!=a || write!=(step==4) || (write && value!=expected))goto fail;
    g->compared=g->address_match=g->control_match=false;
    g->expected_control=g->observed_control=0;
    g->pending=true;g->submitted++;return true;
fail:g->failure=MT76_ADDRESS_ADMISSION;g->failed=true;return false;
}
bool mt76_mac_address_finish(struct mt76_mac_address_gate *g,const uint8_t h[16],bool ok,uint32_t v){
    if(!g || g->failed)return false;
    g->failure=MT76_ADDRESS_STATE;
    if(!g->pending || g->operations>=160 || g->submitted!=g->operations+1)goto fail;
    if(!ok){g->failure=MT76_ADDRESS_TRANSPORT;goto fail;}
    unsigned target=g->operations/8,step=g->operations%8;uint32_t a,expected;
    if(!mt76_mac_address_target(target,h,16,g->previous,&a,&expected))goto fail;
    g->pending=false;
    if(step==0 || step==6){g->mac[target*2+(step==6)]=v;if(v){g->failure=MT76_ADDRESS_MAC;goto fail;}}
    else if(step==1 || step==7){g->core[target*2+(step==7)]=v;if(v!=0xf000f200){g->failure=MT76_ADDRESS_CORE;goto fail;}}
    else if(step==2){g->dma[target]=v;if(v&15){g->failure=MT76_ADDRESS_DMA;goto fail;}}
    else if(step==3){if(v==UINT32_MAX){g->failure=MT76_ADDRESS_ALL_ONES;goto fail;}g->previous=v;}
    else if(step==5){
        if(g->captured_readback && target==1)expected&=0xffff;
        uint32_t public_mask=(target==1 || target==3)?0xffff0000u:0;
        g->compared=true;
        g->expected_control=expected&public_mask;g->observed_control=v&public_mask;
        g->address_match=(v&~public_mask)==(expected&~public_mask);
        g->control_match=g->expected_control==g->observed_control;
        if(v!=expected){g->failure=MT76_ADDRESS_MISMATCH;goto fail;}
    }
    g->failure=MT76_ADDRESS_NONE;g->operations++;return true;
fail:g->failed=true;return false;
}
enum mt76_capture_status mt76_mac_address_apply_profile(struct mt76_mac_address_result *s,
    const struct mt76_mac_address_io *io,const struct mt76_efuse_map *map,const uint8_t *header,size_t size,bool captured_readback){
    if(!s || s->attempted || !io || !io->authorize || !io->transfer || !map || !map->attempted ||
       !map->complete || !map->valid || map->blocks!=2 || map->writes!=2 || !mt76_mac_address_header_valid(header,size))return MT76_CAPTURE_REFUSED;
    *s=(struct mt76_mac_address_result){.attempted=true};uint8_t h[16];for(unsigned i=0;i<16;i++)h[i]=header[i];
    uint32_t previous=0,expected=0,value=0,address=0;enum mt76_capture_status status=MT76_CAPTURE_IO;
    for(unsigned op=0;op<160;op++){
        unsigned target=op/8,step=op%8;bool write=step==4;
        if(!mt76_mac_address_target(target,h,sizeof h,previous,&address,&expected)){status=MT76_CAPTURE_REFUSED;goto done;}
        if(step==0 || step==6)address=0x1004;
        else if(step==1 || step==7)address=0x2000;
        else if(step==2)address=0x208;
        value=write?expected:0;
        if(!io->authorize(io->context)){status=MT76_CAPTURE_CANCELLED;goto done;}
        if(!io->transfer(io->context,op,write,address,&value))goto done;
        s->operations++;if(write)s->writes++;else s->reads++;
        if((step==0 || step==6) && value){status=MT76_CAPTURE_BUSY;goto done;}
        if((step==1 || step==7) && value!=0xf000f200){status=MT76_CAPTURE_BUSY;goto done;}
        if(step==2 && value&15){status=MT76_CAPTURE_BUSY;goto done;}
        if(step==3){if(value==UINT32_MAX){status=MT76_CAPTURE_BUSY;goto done;}previous=value;}
        if(step==5){if(captured_readback && target==1)expected&=0xffff;if(value!=expected){status=MT76_CAPTURE_BUSY;goto done;}s->verified++;}
    }
    if(!io->authorize(io->context)){status=MT76_CAPTURE_CANCELLED;goto done;}
    s->complete=true;status=MT76_CAPTURE_OK;
done:
    for(unsigned i=0;i<sizeof h;i++)((volatile uint8_t *)h)[i]=0;
    return status;
}

enum mt76_capture_status mt76_mac_address_apply(struct mt76_mac_address_result *s,
    const struct mt76_mac_address_io *io,const struct mt76_efuse_map *map,const uint8_t *header,size_t size){
    return mt76_mac_address_apply_profile(s,io,map,header,size,false);
}

bool mt76_firmware_chunk(const uint8_t *image, size_t size, size_t index,
    struct mt76_fw_chunk *out) {
    if (!out) return false;
    *out = (struct mt76_fw_chunk){0};
    struct mt76_firmware_layout layout;
    if (size > 1024*1024 || !mt76_firmware_layout(image, size, &layout)) return false;
    /* Do not let the ILM destination overlap the DLM address window. */
    if (layout.ilm_size > 0x80000-64 || layout.dlm_size > 0x80000) return false;
    const size_t limit = 0x38f0; /* 0x38f8 packet budget less header/trailer. */
    size_t ilm_count = (layout.ilm_size+limit-1)/limit;
    size_t dlm_count = (layout.dlm_size+limit-1)/limit;
    if (index > ilm_count+dlm_count) return false;
    if (index == ilm_count+dlm_count) {
        *out = (struct mt76_fw_chunk){MT76_FW_IVB,32,64,64,64,0};
        return true;
    }
    bool ilm = index < ilm_count;
    size_t pos = (ilm ? index : index-ilm_count)*limit;
    size_t count = (ilm ? layout.ilm_size : layout.dlm_size)-pos;
    if (count > limit) count = limit;
    size_t padded = (count+3)&~(size_t)3;
    *out = (struct mt76_fw_chunk){ilm ? MT76_FW_ILM : MT76_FW_DLM,
        (ilm ? layout.ilm_offset : layout.dlm_offset)+pos,count,padded,padded+8,
        (uint32_t)((ilm ? 64 : 0x80000)+pos)};
    return true;
}

static bool firmware_overlap(const void *a, size_t na, const void *b, size_t nb) {
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return x<=y ? y-x<na : x-y<nb;
}

size_t mt76_firmware_packet(const uint8_t *image, size_t size, size_t index,
    uint8_t *packet, size_t capacity) {
    struct mt76_fw_chunk chunk;
    if (!packet || !mt76_firmware_chunk(image,size,index,&chunk) ||
        chunk.segment == MT76_FW_IVB || capacity < chunk.wire_bytes ||
        firmware_overlap(image,size,packet,chunk.wire_bytes)) return 0;
    /* CPU_TX_PORT=2, command type, unpadded payload length. */
    uint32_t header = (1u<<30) | (2u<<27) | (uint32_t)chunk.bytes;
    for (unsigned i=0;i<4;i++) packet[i]=(uint8_t)(header>>(8*i));
    for (size_t i=0;i<chunk.bytes;i++) packet[4+i]=image[chunk.file_offset+i];
    for (size_t i=4+chunk.bytes;i<chunk.wire_bytes;i++) packet[i]=0;
    return chunk.wire_bytes;
}

enum mt76_upload_status mt76_upload_firmware(struct mt76_firmware_session *session,
    const struct mt76_firmware_io *io, const struct mt76_identity *identity,
    const uint8_t *image, size_t size, uint8_t *scratch, size_t capacity) {
    struct mt76_fw_chunk chunk;
    if (!session || session->attempted || !io || !io->authorize || !io->fce_write ||
        !io->read || !io->write || !io->bulk || !io->activate || !io->delay ||
        !identity || identity->asic!=0x76100002 || identity->mac!=0x76502000 ||
        !scratch || capacity<MT76_FW_PACKET_MAX || !mt76_firmware_chunk(image,size,0,&chunk) ||
        firmware_overlap(image,size,scratch,MT76_FW_PACKET_MAX))
        return MT76_UPLOAD_REFUSED;
    session->attempted=true;
    if (!io->authorize(io->context,image,size,identity)) return MT76_UPLOAD_REFUSED;
    for (size_t index=0;;index++) {
        if (!mt76_firmware_chunk(image,size,index,&chunk)) return MT76_UPLOAD_REFUSED;
        if (chunk.segment==MT76_FW_IVB) {
            if (io->activate(io->context,image+chunk.file_offset,chunk.bytes)!=(int)chunk.bytes)
                return MT76_UPLOAD_IO;
            break;
        }
        size_t length=mt76_firmware_packet(image,size,index,scratch,capacity);
        if (!length) return MT76_UPLOAD_REFUSED;
        if (!io->fce_write(io->context,0x230,chunk.destination) ||
            !io->fce_write(io->context,0x234,(uint32_t)chunk.padded_bytes<<16) ||
            io->bulk(io->context,scratch,length)!=(int)length) return MT76_UPLOAD_IO;
        uint32_t descriptor;
        if (!io->read(io->context,0x9a8,&descriptor) ||
            !io->write(io->context,0x9a8,descriptor+1)) return MT76_UPLOAD_IO;
        if (!io->delay(io->context,5000)) return MT76_UPLOAD_CANCELLED;
    }
    for (unsigned poll=0;poll<1000;poll++) {
        uint32_t ready;
        if (!io->read(io->context,0x730,&ready)) return MT76_UPLOAD_IO;
        /* All-ones is not proof of a live MCU. */
        if (ready!=0xffffffffu && (ready&1)) return MT76_UPLOAD_OK;
        if (!io->delay(io->context,1000)) return MT76_UPLOAD_CANCELLED;
    }
    return MT76_UPLOAD_TIMEOUT;
}

/* Home can pulse the matched adapter's WLAN and RF blocks. This is
 * separate from resetting the firmware loader or the USB controller. */
static bool home_idle(const struct mt76_register_io *r,struct mt76_home_state *s) {
    for(unsigned i=0;i<100;i++) {
        if(!r->read(r->context,0x238,&s->usb) || s->usb==UINT32_MAX ||
           !r->read(r->context,0x208,&s->wpdma) || s->wpdma==UINT32_MAX ||
           !r->read(r->context,0x1200,&s->status) || s->status==UINT32_MAX)
            return false;
        if(!(s->usb&0xc0000000u) && !(s->wpdma&0xau) && !(s->status&3u))return true;
        if(!r->delay(r->context,20))return false;
    }
    return false;
}

static bool home_clocks(const struct mt76_register_io *r,struct mt76_home_state *s) {
    for(unsigned i=0;i<100;i++) {
        if(!r->read(r->context,0x20,&s->clocks) || s->clocks==UINT32_MAX)return false;
        if((s->clocks&0xc00000u)==0xc00000u)return true;
        if(i==99 || !r->delay(r->context,20))return false;
    }
    return false;
}

/* Match mt76x0_chip_onoff's two reset edges. The Air already has GPIO
 * outputs enabled and force-antenna clear. Preserve the entire live word.
 * Always try to release an acknowledged assertion, even on timer failure.
 * A lost USB completion is terminal and must never be retried. */
static bool home_restart(const struct mt76_register_io *r,struct mt76_home_state *s,
                         const struct mt76_identity *id,uint32_t enabled) {
    if(!r->read(r->context,0x80,&s->wlan) || s->wlan!=enabled ||
       (s->wlan&~0x10u)!=0xff000003u)return false;
    s->step=MT76_HOME_ASSERT;
    if(!r->write(r->context,0x80,s->wlan|0xcu))return false;
    bool held=r->delay(r->context,20);
    s->step=MT76_HOME_RELEASE;
    if(!r->write(r->context,0x80,s->wlan))return false;
    s->step=53;
    if(!r->delay(r->context,20) || !held)return false;
    s->pulsed=true;
    if(!r->read(r->context,0x80,&s->released) || s->released!=s->wlan ||
       !home_clocks(r,s))return false;
    s->step=54;
    if(!r->read(r->context,0,&s->asic_after) || s->asic_after!=id->asic)return false;
    for(unsigned i=0;;i++){
        if(!r->read(r->context,0x1000,&s->mac_after))return false;
        if(s->mac_after==id->mac)break;
        if(s->mac_after || i==99 || !r->delay(r->context,20))return false;
    }
    s->step=55;
    uint32_t again;
    if(!r->read(r->context,0x1004,&s->post_mac))return false;
    s->mac_sampled=true;
    if(s->post_mac==0x7003) {
        /* The measured Air reset default holds both CSR and BBP in reset
         * with TX/RX off. Release them into the same disabled MAC state
         * used by firmware preparation. Never accept this before the pulse. */
        s->step=MT76_HOME_MAC_RELEASE;
        if(!home_idle(r,s) || !r->read(r->context,0x1004,&again) || again!=s->post_mac ||
           !r->write(r->context,0x1004,0x20) ||
           !r->read(r->context,0x1004,&s->disabled_mac) || s->disabled_mac!=0x20)return false;
    } else {
        if(s->post_mac&~0x20u)return false;
        s->disabled_mac=s->post_mac;
    }
    s->step=57;
    if(!home_idle(r,s) || !r->read(r->context,0x730,&s->mcu_after))return false;
    s->mcu_sampled=true;
    if(s->mcu_after>1)return false;
    /* A stopped MCU gets a settling interval and two independent startup
     * checks before the normal pinned firmware loader may run. */
    if(!s->mcu_after && !r->delay(r->context,5000))return false;
    s->step=58;
    return r->read(r->context,0x730,&again) && again==s->mcu_after &&
        r->read(r->context,0x1004,&again) && again==s->disabled_mac && home_idle(r,s);
}

enum mt76_home_start mt76_home_startup(struct mt76_home_state *s,
    const struct mt76_register_io *r,const struct mt76_identity *id) {
    if(!s || s->step || !r || !r->read || !r->write || !r->delay || !id ||
       id->asic!=0x76100002 || id->mac!=0x76502000)return MT76_HOME_REFUSED;
    s->step=1;
    if(!r->read(r->context,0x730,&s->mcu))return MT76_HOME_REFUSED;
    if(!s->mcu)return MT76_HOME_COLD;
    if(s->mcu!=1)return MT76_HOME_REFUSED;

    /* Enable clocks before checking whether inherited traffic is idle. */
    s->step=2;
    uint32_t wlan,value;
    if(!r->read(r->context,0x80,&wlan) || (wlan&0xcu))return MT76_HOME_REFUSED;
    if((wlan&3u)!=3u && (!r->write(r->context,0x80,wlan|3u) ||
       !r->delay(r->context,20)))return MT76_HOME_REFUSED;
    if(!r->read(r->context,0x80,&value) || ((value^(wlan|3u))&~0xff00u))
        return MT76_HOME_REFUSED;
    s->step=3;
    if(!home_clocks(r,s))return MT76_HOME_REFUSED;
    s->step=4;
    if(!r->read(r->context,0x1004,&s->mac) || (s->mac&~0x20u) ||
       !home_idle(r,s))return MT76_HOME_REFUSED;
    s->step=5;
    if(!r->read(r->context,0x730,&value) || value!=1 ||
       !r->read(r->context,0x1004,&value) || value!=s->mac)return MT76_HOME_REFUSED;

    if(!home_restart(r,s,id,wlan|3u))return MT76_HOME_REFUSED;
    if(!s->mcu_after){
        s->step=MT76_HOME_RELOAD;
        return MT76_HOME_COLD;
    }
    /* Match the disabled MAC and single-frame USB bulk setup that the
     * native radio reset consumes. Never replay the cold FCE sequence. */
    s->step=6;
    if(!r->write(r->context,0x1004,0x20) ||
       !r->read(r->context,0x1004,&value) || value!=0x20 ||
       !r->write(r->context,0x238,0xc00000) ||
       !r->read(r->context,0x238,&value) || value!=0xc00000)return MT76_HOME_REFUSED;
    s->step=7;
    if(!home_idle(r,s) || s->usb!=0xc00000 ||
       !r->read(r->context,0x1004,&value) || value!=0x20 ||
       !r->read(r->context,0x730,&value) || value!=1)return MT76_HOME_REFUSED;
    s->step=8;
    return MT76_HOME_RESIDENT;
}

enum mt76_upload_status mt76_prepare_firmware(struct mt76_prepare_session *session,
    const struct mt76_prepare_io *io, const struct mt76_identity *identity) {
    if (!session || session->attempted || !io || !io->reset ||
        !io->registers.read || !io->registers.write || !io->registers.delay ||
        !identity || identity->asic!=0x76100002 || identity->mac!=0x76502000)
        return MT76_UPLOAD_REFUSED;
    session->attempted=true;session->prepared=false;
    const struct mt76_register_io *r=&io->registers;
    uint32_t value;
    /* Refuse an already running or unreadable MCU instead of taking it over. */
    if (!r->read(r->context,0x730,&value)) return MT76_UPLOAD_IO;
    if (value==0xffffffffu || (value&1)) return MT76_UPLOAD_REFUSED;
    /* Linux v6.18 mt76x0_set_wlan_state enables the WLAN block and clock
     * before firmware reset. Preserve board GPIO/antenna selection; do not
     * replay its optional RF/GPIO reset sequence. MAC TX/RX stays disabled. */
    if (!r->read(r->context,0x80,&value)) return MT76_UPLOAD_IO;
    if (value==0xffffffffu || (value&0xcu)) return MT76_UPLOAD_REFUSED;
    uint32_t enabled=value|3u;
    if (!r->write(r->context,0x80,enabled)) return MT76_UPLOAD_IO;
    if (!r->delay(r->context,20)) return MT76_UPLOAD_CANCELLED;
    if (!r->read(r->context,0x80,&value)) return MT76_UPLOAD_IO;
    /* GPIO input bits can change independently of this write. */
    if (value==0xffffffffu || ((value^enabled)&~0xff00u)) return MT76_UPLOAD_REFUSED;
    bool clock_ready=false;
    for (unsigned poll=0;poll<100;poll++) {
        if (!r->read(r->context,0x20,&value)) return MT76_UPLOAD_IO;
        if (value==0xffffffffu) return MT76_UPLOAD_REFUSED;
        if ((value&0xc00000u)==0xc00000u) { clock_ready=true;break; }
        if (!r->delay(r->context,20)) return MT76_UPLOAD_CANCELLED;
    }
    if (!clock_ready) return MT76_UPLOAD_TIMEOUT;
    if (!r->read(r->context,0x238,&value)) return MT76_UPLOAD_IO;
    if (value==0xffffffffu || (value&0xc0000000u)) return MT76_UPLOAD_REFUSED;
    uint32_t startup_mac=session->mac_startup?0x2cu:0x20u;
    if (!r->write(r->context,0x238,0x00c00000) ||
        !r->write(r->context,0x1004,startup_mac) ||
        !r->read(r->context,0x1004,&value)) return MT76_UPLOAD_IO;
    /* v1 keeps TX/RX disabled. Explicit v2 tests the upstream startup value;
     * restore disabled MAC before any upload. Never retry an uncertain write. */
    if (value!=startup_mac) return MT76_UPLOAD_REFUSED;
    if (
        !r->read(r->context,0x238,&value)) return MT76_UPLOAD_IO;
    if (value==0xffffffffu || (value&0xc0000000u)) return MT76_UPLOAD_REFUSED;
    if (!r->write(r->context,0x238,value|0x00c00020) ||
        !io->reset(r->context)) return MT76_UPLOAD_IO;
    if (!r->delay(r->context,5000)) return MT76_UPLOAD_CANCELLED;
    static const uint32_t setup[][2] = {
        {0x800,1}, {0x9a0,0x400230}, {0x9a4,1}, {0x9c4,0x44}, {0xa6c,3}
    };
    for (size_t i=0;i<sizeof setup/sizeof setup[0];i++)
        if (!r->write(r->context,setup[i][0],setup[i][1])) return MT76_UPLOAD_IO;
    if (!r->read(r->context,0x238,&value)) return MT76_UPLOAD_IO;
    if (value==0xffffffffu || (value&0xc0000000u)) return MT76_UPLOAD_REFUSED;
    if (!r->write(r->context,0x238,value|(1u<<16)) ||
        !r->write(r->context,0x238,value&~(1u<<16))) return MT76_UPLOAD_IO;
    if (session->mac_startup && !r->write(r->context,0x1004,0x20)) return MT76_UPLOAD_IO;
    if (!r->read(r->context,0x1004,&value)) return MT76_UPLOAD_IO;
    if (value!=0x20) return MT76_UPLOAD_REFUSED;
    session->prepared=true;
    return MT76_UPLOAD_OK;
}

bool mt76_ant_fields_valid(const struct mt76_ant_fields *s){return s && s->attempted && s->complete && s->blocks==2 && s->writes==2 && s->polls>=2 && s->polls<=1024 && s->reads==22+s->polls && s->antenna==0x17ff && s->cfg1==0xffef && s->nic0==0xfd11 && s->nic1==0x1004;}
enum mt76_capture_status mt76_capture_ant_fields(const struct mt76_efuse_map_io *io,
    const struct mt76_identity *identity,struct mt76_ant_fields *s){
    if(!s || s->attempted || !io || !io->authorize || !io->registers.read || !io->registers.write ||
       !io->registers.delay || !identity || identity->asic!=0x76100002 || identity->mac!=0x76502000)return MT76_CAPTURE_REFUSED;
    *s=(struct mt76_ant_fields){.attempted=true};uint8_t data[32]={0};enum mt76_capture_status result=MT76_CAPTURE_IO;
    const struct mt76_register_io *r=&io->registers;uint32_t v,command;
#define MAP_AUTH() do{if(!io->authorize(r->context)){result=MT76_CAPTURE_CANCELLED;goto done;}}while(0)
#define MAP_READ(a) do{MAP_AUTH();if(!r->read(r->context,(a),&v))goto done;s->reads++;}while(0)
#define MAP_GUARDS() do{MAP_READ(0x1004);if(v){result=MT76_CAPTURE_BUSY;goto done;}MAP_READ(0x2000);if(v!=0xf000f200){result=MT76_CAPTURE_BUSY;goto done;}}while(0)
    for(unsigned block=0;block<2;block++){
        MAP_GUARDS();MAP_READ(0x208);if(v&15){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(!mt76_ant_fields_command(v,block,&command)){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_AUTH();if(!r->write(r->context,EFUSE_CTRL,command))goto done;s->writes++;
        for(;;){
            if(s->polls==EFUSE_POLL_BUDGET){result=MT76_CAPTURE_TIMEOUT;goto done;}
            s->polls++;MAP_READ(EFUSE_CTRL);if(v==UINT32_MAX){result=MT76_CAPTURE_BUSY;goto done;}if(!(v&EFUSE_KICK))break;
            MAP_AUTH();if(!r->delay(r->context,1000)){result=MT76_CAPTURE_CANCELLED;goto done;}
        }
        MAP_AUTH();if(!r->delay(r->context,2)){result=MT76_CAPTURE_CANCELLED;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(v==UINT32_MAX || v&EFUSE_KICK || (v&EFUSE_MODE)!=0 || (v&EFUSE_ADDRESS)!=(command&EFUSE_ADDRESS)){
            result=MT76_CAPTURE_BUSY;goto done;
        }
        if((v&63)==63){result=MT76_CAPTURE_EMPTY;goto done;}
        for(unsigned word=0;word<4;word++){MAP_READ(EFUSE_DATA+word*4);for(unsigned byte=0;byte<4;byte++)data[block*16+word*4+byte]=(uint8_t)(v>>(8*byte));}
        MAP_GUARDS();s->blocks++;
    }
    MAP_AUTH();s->complete=true;
    s->antenna=(uint16_t)data[2]|((uint16_t)data[3]<<8);s->cfg1=(uint16_t)data[4]|((uint16_t)data[5]<<8);
    s->nic0=(uint16_t)data[20]|((uint16_t)data[21]<<8);s->nic1=(uint16_t)data[22]|((uint16_t)data[23]<<8);
    s->valid=mt76_ant_fields_valid(s);
    result=s->valid?MT76_CAPTURE_OK:MT76_CAPTURE_REFUSED;
done:
    if(result!=MT76_CAPTURE_OK)s->antenna=s->cfg1=s->nic0=s->nic1=0;
    for(unsigned i=0;i<sizeof data;i++)((volatile uint8_t *)data)[i]=0;
    return result;
#undef MAP_AUTH
#undef MAP_READ
#undef MAP_GUARDS
}

unsigned mt76_trim_decode(uint8_t base,uint8_t correction){
    unsigned initial=base && base!=255?base:0;
    int delta=0;
    if(correction && correction!=255){int magnitude=correction&127;delta=correction&128?magnitude:-magnitude;}
    uint8_t wrapped=(uint8_t)((int)initial-delta);
    return wrapped>0xbf?0xbf:wrapped;
}
bool mt76_trim_fields_valid(const struct mt76_trim_fields *s){
    return s && s->attempted && s->complete && s->blocks==2 && s->writes==2 &&
        s->polls>=2 && s->polls<=1024 && s->reads==22+s->polls &&
        s->nic0==0xfd11 && s->nic1==0x1004 && s->base==0x44 && !s->correction && s->trim==0x44;
}
bool mt76_trim_fields_command(uint32_t previous,unsigned block,uint32_t *command){return efuse_read_command(previous,block,3,command);}
bool mt76_trim_fields_begin(struct mt76_efuse_map_gate *g,bool w,uint32_t a,uint32_t v){return efuse_begin(g,3,w,a,v);}
bool mt76_trim_fields_finish(struct mt76_efuse_map_gate *g,bool ok,uint32_t v){return efuse_finish(g,3,ok,v);}
enum mt76_capture_status mt76_capture_trim_fields(const struct mt76_efuse_map_io *io,
    const struct mt76_identity *identity,struct mt76_trim_fields *s){
    if(!s || s->attempted || !io || !io->authorize || !io->registers.read || !io->registers.write ||
       !io->registers.delay || !identity || identity->asic!=0x76100002 || identity->mac!=0x76502000)return MT76_CAPTURE_REFUSED;
    *s=(struct mt76_trim_fields){.attempted=true};uint8_t data[32]={0};enum mt76_capture_status result=MT76_CAPTURE_IO;
    const struct mt76_register_io *r=&io->registers;uint32_t v,command;
#define MAP_AUTH() do{if(!io->authorize(r->context)){result=MT76_CAPTURE_CANCELLED;goto done;}}while(0)
#define MAP_READ(a) do{MAP_AUTH();if(!r->read(r->context,(a),&v))goto done;s->reads++;}while(0)
#define MAP_GUARDS() do{MAP_READ(0x1004);if(v){result=MT76_CAPTURE_BUSY;goto done;}MAP_READ(0x2000);if(v!=0xf000f200){result=MT76_CAPTURE_BUSY;goto done;}}while(0)
    for(unsigned block=0;block<2;block++){
        MAP_GUARDS();MAP_READ(0x208);if(v&15){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(!mt76_trim_fields_command(v,block,&command)){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_AUTH();if(!r->write(r->context,EFUSE_CTRL,command))goto done;s->writes++;
        for(;;){
            if(s->polls==EFUSE_POLL_BUDGET){result=MT76_CAPTURE_TIMEOUT;goto done;}
            s->polls++;MAP_READ(EFUSE_CTRL);if(v==UINT32_MAX){result=MT76_CAPTURE_BUSY;goto done;}if(!(v&EFUSE_KICK))break;
            MAP_AUTH();if(!r->delay(r->context,1000)){result=MT76_CAPTURE_CANCELLED;goto done;}
        }
        MAP_AUTH();if(!r->delay(r->context,2)){result=MT76_CAPTURE_CANCELLED;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(v==UINT32_MAX || v&EFUSE_KICK || (v&EFUSE_MODE)!=0 || (v&EFUSE_ADDRESS)!=(command&EFUSE_ADDRESS)){
            result=MT76_CAPTURE_BUSY;goto done;
        }
        if((v&63)==63){result=MT76_CAPTURE_EMPTY;goto done;}
        for(unsigned word=0;word<4;word++){MAP_READ(EFUSE_DATA+word*4);for(unsigned byte=0;byte<4;byte++)data[block*16+word*4+byte]=(uint8_t)(v>>(8*byte));}
        MAP_GUARDS();s->blocks++;
    }
    MAP_AUTH();s->complete=true;
    s->nic0=(uint16_t)data[4]|((uint16_t)data[5]<<8);s->nic1=(uint16_t)data[6]|((uint16_t)data[7]<<8);
    s->base=data[10];s->correction=data[27];s->trim=(uint8_t)mt76_trim_decode(s->base,s->correction);
    s->valid=mt76_trim_fields_valid(s);
    result=s->valid?MT76_CAPTURE_OK:MT76_CAPTURE_REFUSED;
done:
    if(result!=MT76_CAPTURE_OK)s->base=s->correction=s->trim=0,s->nic0=s->nic1=0;
    for(unsigned i=0;i<sizeof data;i++)((volatile uint8_t *)data)[i]=0;
    return result;
#undef MAP_AUTH
#undef MAP_READ
#undef MAP_GUARDS
}

void mt76_rx_gain_decode(uint8_t lna,uint16_t rssi,struct mt76_rx_fields *s){
    if(!s)return;
    s->lna_raw=lna;s->lna=lna==255?0:lna;s->rssi_clamped=0;
    for(unsigned i=0;i<2;i++){int v=(rssi>>(8*i))&255;if(v&128)v-=256;if(v < -10 || v > 10){v=0;s->rssi_clamped|=1u<<i;}s->rssi[i]=v;}
    uint8_t gain=(uint8_t)(0x4e - s->lna*2);
    s->agc8=(0x16344ef0u&~0x7f00u)|((uint32_t)(gain&127)<<8);
}
bool mt76_rx_fields_valid(const struct mt76_rx_fields *s){
    if(!s || !s->attempted || !s->complete || s->blocks!=1 || s->writes!=1 || s->polls<1 || s->polls>1024 || s->reads!=11+s->polls || s->lna!=(s->lna_raw==255?0:s->lna_raw))return false;
    if(s->rssi_clamped>3)return false;
    for(unsigned i=0;i<2;i++)if(s->rssi[i] < -10 || s->rssi[i] > 10 || ((s->rssi_clamped&(1u<<i)) && s->rssi[i]))return false;
    uint8_t gain=(uint8_t)(0x4e - s->lna*2);return s->agc8==((0x16344ef0u&~0x7f00u)|((uint32_t)(gain&127)<<8));
}
bool mt76_rx_fields_command(uint32_t previous,unsigned block,uint32_t *command){return efuse_read_command(previous,block,4,command);}
bool mt76_rx_fields_begin(struct mt76_efuse_map_gate *g,bool w,uint32_t a,uint32_t v){return efuse_begin(g,4,w,a,v);}
bool mt76_rx_fields_finish(struct mt76_efuse_map_gate *g,bool ok,uint32_t v){return efuse_finish(g,4,ok,v);}

void mt76_gain5_decode(uint8_t primary,uint8_t high,uint16_t rssi,struct mt76_gain5_fields *s){
    if(!s)return;
    s->valid=false;s->primary=primary;s->high_raw=high;s->rssi_raw=rssi;
    s->fallback=!high || high==255;unsigned lna=s->fallback?primary:high;s->lna=lna==255?0:lna;s->clamped=0;
    for(unsigned i=0;i<2;i++){int v=(rssi>>(8*i))&255;if(v&128)v-=256;if(v < -10 || v > 10){v=0;s->clamped|=1u<<i;}s->rssi[i]=v;}
    uint8_t gain=(uint8_t)(84-s->lna*2);s->agc8=(0x122c54f2u&~0x7f00u)|((uint32_t)(gain&127)<<8);
}
static bool gain5_content(const struct mt76_gain5_fields *s){
    if(!s || !s->transport.valid || !mt76_rx_fields_valid(&s->transport))return false;
    struct mt76_gain5_fields expected={0};mt76_gain5_decode(s->primary,s->high_raw,s->rssi_raw,&expected);
    return s->fallback==expected.fallback && s->lna==expected.lna && s->clamped==expected.clamped &&
        s->rssi[0]==expected.rssi[0] && s->rssi[1]==expected.rssi[1] && s->agc8==expected.agc8;
}
bool mt76_gain5_valid(const struct mt76_gain5_fields *s){return s && s->valid && gain5_content(s);}

static enum mt76_capture_status capture_rx_fields(const struct mt76_efuse_map_io *io,
    const struct mt76_identity *identity,struct mt76_rx_fields *s,struct mt76_gain5_fields *gain5){
    if(!s || s->attempted || !io || !io->authorize || !io->registers.read || !io->registers.write ||
       !io->registers.delay || !identity || identity->asic!=0x76100002 || identity->mac!=0x76502000)return MT76_CAPTURE_REFUSED;
    *s=(struct mt76_rx_fields){.attempted=true};uint8_t data[16]={0};enum mt76_capture_status result=MT76_CAPTURE_IO;
    const struct mt76_register_io *r=&io->registers;uint32_t v,command;
#define MAP_AUTH() do{if(!io->authorize(r->context)){result=MT76_CAPTURE_CANCELLED;goto done;}}while(0)
#define MAP_READ(a) do{MAP_AUTH();if(!r->read(r->context,(a),&v))goto done;s->reads++;}while(0)
#define MAP_GUARDS() do{MAP_READ(0x1004);if(v){result=MT76_CAPTURE_BUSY;goto done;}MAP_READ(0x2000);if(v!=0xf000f200){result=MT76_CAPTURE_BUSY;goto done;}}while(0)
    for(unsigned block=0;block<1;block++){
        MAP_GUARDS();MAP_READ(0x208);if(v!=0x40000050){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(!mt76_rx_fields_command(v,block,&command)){result=MT76_CAPTURE_BUSY;goto done;}
        MAP_AUTH();if(!r->write(r->context,EFUSE_CTRL,command))goto done;s->writes++;
        for(;;){
            if(s->polls==EFUSE_POLL_BUDGET){result=MT76_CAPTURE_TIMEOUT;goto done;}
            s->polls++;MAP_READ(EFUSE_CTRL);if(v==UINT32_MAX){result=MT76_CAPTURE_BUSY;goto done;}if(!(v&EFUSE_KICK))break;
            MAP_AUTH();if(!r->delay(r->context,1000)){result=MT76_CAPTURE_CANCELLED;goto done;}
        }
        MAP_AUTH();if(!r->delay(r->context,2)){result=MT76_CAPTURE_CANCELLED;goto done;}
        MAP_READ(EFUSE_CTRL);
        if(v==UINT32_MAX || v&EFUSE_KICK || (v&EFUSE_MODE)!=0 || (v&EFUSE_ADDRESS)!=(command&EFUSE_ADDRESS)){
            result=MT76_CAPTURE_BUSY;goto done;
        }
        if((v&63)==63){result=MT76_CAPTURE_EMPTY;goto done;}
        for(unsigned word=0;word<4;word++){MAP_READ(EFUSE_DATA+word*4);for(unsigned byte=0;byte<4;byte++)data[block*16+word*4+byte]=(uint8_t)(v>>(8*byte));}
        MAP_GUARDS();s->blocks++;
    }
    MAP_AUTH();s->complete=true;
    mt76_rx_gain_decode(data[4],(uint16_t)data[6]|((uint16_t)data[7]<<8),s);
    s->valid=mt76_rx_fields_valid(s);
    if(gain5){mt76_gain5_decode(data[5],data[13],(uint16_t)data[10]|((uint16_t)data[11]<<8),gain5);gain5->valid=gain5_content(gain5);}
    result=(gain5?mt76_gain5_valid(gain5):s->valid)?MT76_CAPTURE_OK:MT76_CAPTURE_REFUSED;
done:
    if(result!=MT76_CAPTURE_OK)s->lna_raw=s->lna=s->rssi_clamped=0,s->rssi[0]=s->rssi[1]=0,s->agc8=0;
    if(result!=MT76_CAPTURE_OK && gain5){struct mt76_rx_fields transport=gain5->transport;*gain5=(struct mt76_gain5_fields){.transport=transport};}
    for(unsigned i=0;i<sizeof data;i++)((volatile uint8_t *)data)[i]=0;
    return result;
#undef MAP_AUTH
#undef MAP_READ
#undef MAP_GUARDS

}

enum mt76_capture_status mt76_capture_rx_fields(const struct mt76_efuse_map_io *io,const struct mt76_identity *id,struct mt76_rx_fields *s){return capture_rx_fields(io,id,s,0);}
enum mt76_capture_status mt76_capture_gain5(const struct mt76_efuse_map_io *io,const struct mt76_identity *id,struct mt76_gain5_fields *s){return s?capture_rx_fields(io,id,&s->transport,s):MT76_CAPTURE_REFUSED;}
