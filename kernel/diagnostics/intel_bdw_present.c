#include <srvros/intel_bdw_present.h>

static struct scanout_memory *buffer(const struct intel_bdw_present *present,unsigned target)
{
    return (struct scanout_memory *)present->config.buffers[target-1].object;
}

static bool intact(const struct intel_bdw_present_config *config,unsigned target)
{
    const struct scanout_memory_token *token=&config->buffers[target-1];
    const struct scanout_memory *memory=token->object;
    const struct scanout_publication *publication=memory ? &memory->publication : 0;
    return publication && memory->object==memory && memory->state==MEM_GPU && !memory->busy && !memory->closing &&
        memory->epoch==token->epoch && memory->owner==token->owner &&
        memory->physical==config->profile.physical[target] &&
        memory->layout.width==config->profile.width && memory->layout.height==config->profile.height &&
        memory->layout.pitch==config->profile.pitch && memory->layout.tiled==((config->route.control>>10)&1) &&
        memory->backing_pages>=128 && memory->layout.pages==memory->backing_pages-128 &&
        (uint64_t)memory->backing_pages*4096==config->route.mapped_bytes &&
        publication->space==memory->space && memory->range.object==memory->space &&
        publication->range.epoch==memory->range.epoch &&
        publication->range.serial==memory->range.serial && publication->range.slot==memory->range.slot &&
        publication->range.first==memory->range.first && publication->range.pages==memory->backing_pages &&
        memory->range.pages==memory->backing_pages && publication->owner==token->owner &&
        scanout_publish_mapping_held(publication,&memory->publication_token);
}

static uint64_t address(const struct intel_bdw_present *present,unsigned target)
{
    return target ? (uint64_t)buffer(present,target)->publication.range.first*4096 : present->config.route.from_gpu;
}

static const void *mapping(const struct intel_bdw_present *present,unsigned target)
{
    return target ? &buffer(present,target)->publication.range : present->config.route.from_mapping;
}

static bool callable(const struct intel_bdw_present *present)
{
    return present && present->object==present && !present->busy &&
        (present->lifetime.state==SCANOUT_ACTIVE || present->lifetime.state==SCANOUT_CLOSING);
}

static bool finish(struct intel_bdw_present *present,bool ok)
{
    if (!ok) (void)scanout_poison(&present->lifetime,present->lifetime.epoch,SCANOUT_PUBLICATION);
    present->busy=false;
    return ok;
}

static bool buffers_intact(const struct intel_bdw_present *present)
{
    return intact(&present->config,1) && intact(&present->config,2);
}

static bool held(const struct intel_bdw_present *present)
{
    return buffers_intact(present) && present->io.held(present->io.flip.ctx,present) &&
        buffers_intact(present);
}

bool intel_bdw_present_open(struct intel_bdw_present *present,struct scanout_pool *pool,uint64_t owner,
    const struct intel_bdw_present_config *config,struct intel_bdw_present_io io)
{
    if (!present || present->object || present->busy || !config || config->profile.mode!=SCANOUT_HARDWARE ||
        config->sequence_floor==UINT64_MAX ||
        !intact(config,1) || !intact(config,2) || config->buffers[0].object==config->buffers[1].object ||
        config->buffers[0].object->publication.readers || config->buffers[1].object->publication.readers ||
        config->buffers[0].owner!=owner || config->buffers[1].owner!=owner ||
        !io.flip.ctx || config->route.provider!=io.flip.ctx || !io.flip.ownership || !io.flip.read ||
        !io.flip.write || !io.flip.now || !io.held || !io.old_reader_retired ||
        !config->route.owner || !config->route.lifetime || !config->route.from_mapping ||
        !config->route.root || (config->route.root&4095) || !config->route.epoch ||
        config->route.vendor!=0x8086 || config->route.device!=0x1626 ||
        (config->route.control&~0xfd000400u) || !(config->route.control&0x80000000u) ||
        ((config->route.control>>26)&15)!=6 || (config->route.source_size&~0x1fff0fffu) ||
        !config->route.ggtt_address_bytes || config->route.ggtt_address_bytes>0x100000000ull ||
        (config->route.ggtt_address_bytes&4095) || config->route.stride>32768 ||
        config->route.stride!=config->profile.pitch ||
        (config->route.source_size>>16)+1!=config->profile.width ||
        (config->route.source_size&4095)+1!=config->profile.height) return false;

    uint64_t span=config->route.mapped_bytes;
    uint64_t limit=config->route.ggtt_address_bytes;
    uint64_t gpu[3]={config->route.from_gpu,(uint64_t)config->buffers[0].object->range.first*4096,
                     (uint64_t)config->buffers[1].object->range.first*4096};
    for (unsigned i=0;i<3;i++) {
        uint64_t physical=config->profile.physical[i];
        if (!span || span>limit || gpu[i]>limit-span || (gpu[i]&0x3ffff) || physical>UINT64_MAX-span)
            return false;
        for (unsigned j=0;j<i;j++) {
            uint64_t other=config->profile.physical[j];
            if ((gpu[i]<gpu[j]+span && gpu[j]<gpu[i]+span) ||
                (physical<other+span && other<physical+span)) return false;
        }
    }
    *present=(struct intel_bdw_present){.config=*config,.io=io,.busy=true};
    uint64_t now=io.flip.now(io.flip.ctx);
    if (!now || !scanout_open(&present->lifetime,pool,&config->profile,owner,now)) {
        present->busy=false;
        return false;
    }
    present->lifetime.serial=config->sequence_floor;
    present->object=present;
    return finish(present,held(present));
}

bool intel_bdw_present_copy(struct intel_bdw_present *present,
    bool (*write_and_publish)(void *,uint64_t,uint64_t),void *ctx)
{
    if (!callable(present) || !write_and_publish) return false;
    struct scanout_lifetime *lifetime=&present->lifetime;
    struct scanout_token copy;
    if (!scanout_copy_begin(lifetime,lifetime->owner,lifetime->epoch,&copy)) return false;
    present->busy=true;
    if (!held(present)) return finish(present,false);
    struct scanout_memory *memory=buffer(present,copy.target);
    bool copied=scanout_memory_update_mapped(memory,&present->config.buffers[copy.target-1],write_and_publish,ctx);
    if (!held(present) || !scanout_copy_end(lifetime,&copy,copied)) return finish(present,false);
    present->busy=false;
    return copied;
}

bool intel_bdw_present_submit(struct intel_bdw_present *present)
{
    if (!callable(present)) return false;
    struct scanout_lifetime *lifetime=&present->lifetime;
    present->busy=true;
    if (!held(present)) return finish(present,false);
    uint64_t now=present->io.flip.now(present->io.flip.ctx);
    if (!scanout_request(lifetime,lifetime->owner,lifetime->epoch,now,&present->pending)) {
        present->busy=false;
        return false;
    }
    unsigned from=lifetime->front,to=present->pending.target;
    if (to) {
        struct scanout_memory *memory=buffer(present,to);
        if (!scanout_publish_pin_reader(&memory->publication,&memory->publication_token,&present->readers[to-1]))
            return finish(present,false);
    }
    present->flip=(struct intel_bdw_primary_flip){0};
    present->retirement_polls=0;
    present->source=(struct bdw_flip_source){.object=&present->source,.binding=present->config.route};
    struct bdw_flip_binding *binding=&present->source.binding;
    binding->from_mapping=mapping(present,from);
    binding->to_mapping=mapping(present,to);
    binding->from_gpu=address(present,from);
    binding->to_gpu=address(present,to);
    binding->admitted_at=now;
    binding->sequence=present->pending.serial;
    if (!intel_bdw_primary_flip_begin(&present->flip,&present->source,present->io.flip))
        return finish(present,false);
    now=present->io.flip.now(present->io.flip.ctx);
    return finish(present,scanout_issued(lifetime,&present->pending,SCANOUT_ISSUED,now));
}

enum bdw_flip_status intel_bdw_present_poll(struct intel_bdw_present *present)
{
    if (!callable(present) || present->lifetime.phase!=SCANOUT_PENDING) return BDW_FLIP_INVALID;
    present->busy=true;
    struct scanout_lifetime *lifetime=&present->lifetime;
    struct bdw_flip_io *io=&present->io.flip;
    if (!held(present) || !scanout_tick(lifetime,lifetime->epoch,io->now(io->ctx)) ||
        present->pending.object!=lifetime || present->pending.epoch!=lifetime->epoch ||
        present->pending.serial!=lifetime->request_serial || present->pending.target!=lifetime->target ||
        present->pending.mode!=SCANOUT_HARDWARE) goto fault;
    enum bdw_flip_status status=BDW_FLIP_DONE;
    if (present->flip.p.state==BDW_FLIP_LATCHED) {
        if (!intel_bdw_primary_flip_recheck(&present->flip)) goto fault;
    } else {
        status=intel_bdw_primary_flip_poll(&present->flip);
    }
    if (status!=BDW_FLIP_DONE && status!=BDW_FLIP_WAIT) goto fault;
    if (status==BDW_FLIP_WAIT) {
        present->busy=false;
        return BDW_FLIP_WAIT;
    }
    ++present->retirement_polls;
    if (!present->io.old_reader_retired(io->ctx,&present->flip)) {
        if (present->retirement_polls==BDW_FLIP_POLLS) goto fault;
        present->busy=false;
        return BDW_FLIP_WAIT;
    }
    if (!held(present) || !scanout_tick(lifetime,lifetime->epoch,io->now(io->ctx)) ||
        !buffers_intact(present)) goto fault;
    /* The retirement callback can span a plane change. Keep both reader
     * pins until fresh programmed and live samples agree on the target. */
    if (!intel_bdw_primary_flip_recheck(&present->flip) ||
        !scanout_tick(lifetime,lifetime->epoch,io->now(io->ctx)) ||
        !buffers_intact(present)) goto fault;
    unsigned from=lifetime->front;
    if (from) {
        struct scanout_reader *reader=&present->readers[from-1];
        if (!scanout_publish_unpin_reader(&buffer(present,from)->publication,reader)) goto fault;
        *reader=(struct scanout_reader){0};
    }
    if (!scanout_complete(lifetime,&present->pending,present->pending.target,SCANOUT_HARDWARE,lifetime->last_us))
        goto fault;
    present->busy=false;
    return BDW_FLIP_DONE;
fault:
    (void)finish(present,false);
    return BDW_FLIP_FAILED;
}

bool intel_bdw_present_close(struct intel_bdw_present *present)
{
    if (!callable(present)) return false;
    present->busy=true;
    return finish(present,held(present) && scanout_close(&present->lifetime,present->lifetime.owner,present->lifetime.epoch));
}
