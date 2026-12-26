/* A conditional source model for the single-image host experiment only.
 * The bounds are a predicate on hypothetical AHCI traffic, never a bus
 * filter. Independent authority has to prevent new work and report loss.
 * No descriptor, command list, FIS or register contents are accessed. */
#if !__STDC_HOSTED__ || !defined(SRVROS_DMA_HOST_TEST)
#error host only
#endif
enum { SSD_INDEX=18, SSD_BIT=1u<<SSD_INDEX };
enum ssd_need {
    SUBMIT_HELD=1, BASES_HELD=2, CPU_WRITERS_HELD=4, FIRMWARE_HELD=8,
    ROUTING_HELD=16, MESSAGES_OFF=32, PAGES_EXCLUSIVE=64, STANDARD_DEVICE=128,
    SSD_NEEDS=255
};
enum ssd_access { LIST_READ, RECEIVE_WRITE, DATA_TRANSFER, IRQ_MESSAGE };
enum ssd_fault { SOURCE_OK, WRONG_RECEIPT, OLD_TRAFFIC, LOST_SOURCE, EXTRA_COMMAND, BAD_MESSAGE };
static struct {
    struct post_identity owner;
    uint64_t list, fis, generation, stamp, ticket;
    unsigned holds, events, received;
    bool lost, closed;
} storage;
static struct {
    enum ssd_fault fault;
    unsigned absent, phase;
} storage_test;

static bool ssd_held(const struct post_lease *a) {
    const struct pci_device *d=pci_device_at(SSD_INDEX);
    if(!storage.lost && !storage.closed && storage.holds==SSD_NEEDS &&
       storage.generation && storage.generation==storage.stamp &&
       same_identity(&storage.owner,&a->id) && storage.owner.epoch==boot.pair.token.epoch &&
       d && requester_id(d)==0x400 && d->device_id==0xa801 && d->vendor_id==0x144d &&
       current.command[SSD_INDEX]==6 && current.gsts==0x41000000 &&
       storage.list==COMMAND_LIST && storage.fis==RECEIVED_FIS &&
       current.list==storage.list && current.fis==storage.fis &&
       pmm_frames_have_tag(storage.list,1,PMM_FRAME_RESERVED) &&
       pmm_frames_have_tag(storage.fis,1,PMM_FRAME_RESERVED) &&
       a->start[0]==0x100000000ull && a->end[0]==0x101800000ull &&
       storage.list+4096<=a->start[0] && storage.fis+4096<=a->start[0])return true;
    storage.lost=true;
    return false;
}
static bool ssd_extent(enum ssd_access kind,uint64_t address,uint64_t bytes) {
    if(kind!=LIST_READ && kind!=RECEIVE_WRITE)return false;
    uint64_t base=kind==LIST_READ?storage.list:storage.fis;
    uint64_t size=kind==LIST_READ?1024:256;
    return bytes && bytes<=size && address>=base && address-base<=size-bytes;
}
static void ssd_open(struct post_lease *a) {
    storage.owner=a->id;
    storage.list=current.list;
    storage.fis=current.fis;
    storage.stamp=storage.generation=a->since;
    storage.holds=SSD_NEEDS & ~storage_test.absent;
    /* All remaining route bits are still external fixture inputs. */
    for(unsigned i=0;i<DESTINATIONS;i++)a->denied[i]&=~SSD_BIT;
    if(ssd_held(a))for(unsigned i=0;i<DESTINATIONS;i++)
        if(i!=PRIVATE_B)a->denied[i]|=SSD_BIT;
}
static bool ssd_receipt(const struct post_lease *a,uint64_t ticket,bool gpu) {
    /* A scoped independent completion covers all prior work, including
     * already posted writes. A quiet command sample cannot supply it. */
    if(!ssd_held(a) || !ticket)return false;
    if(!gpu) {
        if(storage.ticket || storage_test.fault==OLD_TRAFFIC)return false;
        storage.ticket=storage_test.fault==WRONG_RECEIPT?ticket+1:ticket;
    }
    return storage.ticket==ticket;
}
static bool ssd_event(const struct post_lease *a,enum ssd_access kind,uint64_t addr,uint64_t bytes) {
    if(!ssd_held(a) || !ssd_extent(kind,addr,bytes))storage.lost=true;
    if(!storage.lost && kind==RECEIVE_WRITE)++storage.received;
    return !storage.lost;
}
bool checkout_storage(enum checkout_phase phase) {
    const struct post_lease *a=&boot.source->post.lease;
    if(!boot.post.single || boot.post.revoked || !boot.post.completion ||
       !storage.ticket || storage.ticket!=boot.post.ticket || phase!=storage.events ||
       !trusted(false))return false;
    ++storage.events;
    if(phase==storage_test.phase)switch(storage_test.fault) {
    case LOST_SOURCE:
        ++storage.generation; /* A reported lapse even with matching registers. */
        break;
    case EXTRA_COMMAND:
        ssd_event(a,DATA_TRANSFER,boot.pair.physical[0][2]+1359*4096ull,512);
        break;
    case BAD_MESSAGE:
        ssd_event(a,IRQ_MESSAGE,0xc0000000,4);
        break;
    default:break;
    }
    /* Exercise legal traffic through return. No access to real SSD data. */
    return ssd_event(a,LIST_READ,current.list+992,32) &&
           ssd_event(a,RECEIVE_WRITE,current.fis,256) && trusted(false);
}
