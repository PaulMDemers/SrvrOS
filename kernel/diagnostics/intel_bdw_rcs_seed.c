#include <srvros/intel_bdw_rcs_seed.h>
#include <stddef.h>

/* The executor has no GGTT writer. Its only device memory accesses are to
 * the 24 pages already translated in this low linear interval. */
struct seed_run {
    struct bdw_seed_trial *trial;
    struct bdw_seed_source *source;
    struct bdw_seed_source expected;
    struct bdw_seed_io io;
};

/* A reservation excludes other SrvrOS borrowers. Only the independent
 * provider can establish whether the bytes may be overwritten. */
bool intel_bdw_seed_reserved(const struct scanout_interval *loan,const void *driver,
                             uint64_t serial,uint64_t parent_serial)
{
    if (!loan || !driver || !serial || !parent_serial || loan->serial!=serial ||
        loan->driver!=driver || loan->firmware || loan->sealed || !loan->lender ||
        !scanout_interval_held(loan,0xc0000000,0xb0000000,0x10000000,0x2200000,
            (struct scanout_space_range){BDW_SEED_FIRST,BDW_SEED_SPAN})) return false;
    const struct scanout_interval *p=loan->lender;
    return scanout_interval_held(p,0xc0000000,0xb0000000,0x10000000,0x2200000,
        (struct scanout_space_range){BDW_SEED_FIRST,1536}) && p->driver==driver &&
        p->serial==parent_serial && !p->firmware && !p->lender && !p->sealed;
}

static bool identity(const struct seed_run *r)
{
    const struct bdw_seed_source *s=r->source,*e=&r->expected;
    return r->trial->self==r->trial && r->trial->source==s && s->self==s &&
        s->consumer==r->trial && s->owner==e->owner && s->root==e->root &&
        s->loan==e->loan && s->generation==e->generation && s->parent_serial==e->parent_serial &&
        intel_bdw_seed_reserved(e->loan,e->owner,e->serial,e->parent_serial) &&
        s->epoch==e->epoch && s->serial==e->serial && s->deadline==e->deadline &&
        s->config.pdp0==e->config.pdp0 && s->config.context_id==e->config.context_id &&
        s->config.marker==e->config.marker;
}

static bool guard(struct seed_run *r)
{
    if (!identity(r) || !r->io.held(r->source) || !identity(r)) return false;
    uint64_t at=r->io.now(r->expected.owner);
    if (!at || at<r->trial->last || at>=r->expected.deadline || !identity(r)) return false;
    r->trial->last=at;
    return true;
}

static bool translation(struct seed_run *r,unsigned i)
{
    uint64_t pte=0;
    return i<BDW_SEED_SPAN && guard(r) &&
        r->io.pte(r->expected.owner,BDW_SEED_FIRST+i,&pte) &&
        pte==BDW_SEED_PHYSICAL+4096ull*i+1 && guard(r) &&
        (!bdw_seed_used(i) || (r->io.exclusive(r->source,pte-1)==r->expected.generation && guard(r)));
}

static bool inventory(struct seed_run *r)
{
    for (unsigned i=0;i<BDW_SEED_SPAN;++i)
        if (!translation(r,i)) return false;
    return true;
}

static bool banks(struct seed_run *r)
{
    for (unsigned i=0;i<8;++i) {
        uint32_t value=0;
        if (!guard(r) || !r->io.bank(r->expected.owner,i,&value) ||
            value!=0x40400000 || !guard(r)) return false;
    }
    return true;
}

static bool capture(struct seed_run *r,struct bdw_seed_image *out,const struct bdw_seed_image *match)
{
    for (unsigned i=0;i<BDW_SEED_SPAN;++i) {
        if (!bdw_seed_used(i)) continue;
        if (!translation(r,i) ||
            !r->io.read(r->expected.owner,BDW_SEED_FIRST+i,out->page[i]) ||
            !translation(r,i)) return false;
        if (match) for (unsigned j=0;j<BDW_SEED_WORDS;++j)
            if (out->page[i][j]!=match->page[i][j]) return false;
    }
    return true;
}

/* Catch damage to the private recovery copy before any rollback write.
 * The owner must also exclude other writers to the trial's CPU storage. */
static uint64_t backup_hash(const struct bdw_seed_image *image)
{
    uint64_t h=14695981039346656037ull;
    for (unsigned i=0;i<BDW_SEED_SPAN;++i)
        if (bdw_seed_used(i)) for (unsigned j=0;j<BDW_SEED_WORDS;++j)
            h=(h^image->page[i][j])*1099511628211ull;
    return h;
}

static bool transfer(struct seed_run *r,bool restore)
{
    struct bdw_seed_trial *t=r->trial;
    const struct bdw_seed_image *in=restore ? &t->backup : &t->image;
    for (unsigned n=0;n<BDW_SEED_SPAN;++n) {
        unsigned i=restore ? BDW_SEED_SPAN-1-n : n;
        if (!bdw_seed_used(i)) continue;
        if (!translation(r,i)) return false;
        t->retained=true;
        if (!r->io.write(r->expected.owner,BDW_SEED_FIRST+i,in->page[i]) ||
            !translation(r,i)) return false;
        if (restore) ++t->restores;
        else ++t->installs;
    }
    return guard(r) && r->io.sync(r->expected.owner) && guard(r) &&
        capture(r,&t->readback,in) && inventory(r);
}

bool intel_bdw_seed_execute(struct bdw_seed_trial *t,struct bdw_seed_source *s,struct bdw_seed_io io)
{
    if (!t || !s || (uintptr_t)t>UINTPTR_MAX-sizeof(*t) || (uintptr_t)s>UINTPTR_MAX-sizeof(*s) ||
        ((uintptr_t)t+sizeof(*t)>(uintptr_t)s && (uintptr_t)s+sizeof(*s)>(uintptr_t)t) ||
        t->self || t->source || t->retained || t->issued || t->restored || t->last ||
        t->installs || t->restores || t->descriptor || s->self!=s || s->consumer ||
        !s->owner || !s->root || (s->root&4095) || !s->epoch || !s->serial ||
        !s->generation || !io.exclusive || s->config.marker!=bdw_seed_marker(s->epoch,s->serial) ||
        !s->config.marker || !s->deadline || !io.held || !io.now || !io.pte ||
        !io.read || !io.write || !io.sync || !io.bank || !io.run) return false;
    t->self=t;
    t->source=s;
    s->consumer=t;
    struct seed_run r={t,s,*s,io};
    uint64_t descriptor;
    if (!guard(&r) || !inventory(&r) || !banks(&r) ||
        !intel_bdw_seed_build(&r.expected.config,&t->image,&descriptor)) return false;
    t->descriptor=descriptor;
    if (!identity(&r) ||
        !capture(&r,&t->backup,NULL) || !capture(&r,&t->readback,&t->backup) ||
        t->descriptor!=descriptor || !intel_bdw_seed_verify(&r.expected.config,&t->image,descriptor)) return false;
    const uint64_t recovery=backup_hash(&t->backup);
    if (!transfer(&r,false) || t->installs!=BDW_SEED_USED ||
        !intel_bdw_seed_verify(&r.expected.config,&t->readback,descriptor) ||
        !banks(&r) || backup_hash(&t->backup)!=recovery || !guard(&r) || t->descriptor!=descriptor) return false;

    const uint64_t before=t->last;
    const uint32_t hwsp=(BDW_SEED_FIRST+1)*4096;
    struct bdw_seed_event event={0};
    t->issued=true;
    if (!io.run(s,descriptor,hwsp,&event) || !guard(&r) ||
        t->descriptor!=descriptor || event.descriptor!=descriptor || event.hwsp!=hwsp || event.serial!=s->serial ||
        event.epoch!=s->epoch || event.started<before || event.completed<=event.started ||
        event.retired<=event.completed || event.retired>t->last || !banks(&r) ||
        !capture(&r,&t->readback,NULL) || !inventory(&r) ||
        !intel_bdw_seed_observed(&r.expected.config,&t->readback,descriptor,event.restored) ||
        backup_hash(&t->backup)!=recovery || !transfer(&r,true) ||
        t->restores!=BDW_SEED_USED || backup_hash(&t->readback)!=recovery ||
        !banks(&r) || !guard(&r))
        return false;
    t->event=event;
    t->restored=true;
    t->retained=false;
    return true;
}
