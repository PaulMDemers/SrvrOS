#include <srvros/filesystem.h>
/* One explicit USB workspace. Boot/root files remain in RAM. */
#include <srvros/workspace.h>
#include <srvros/workspace_image.h>
#include <srvros/block.h>
#include <srvros/console.h>
#include <srvros/exfat.h>
#include <srvros/process.h>
#include <srvros/scheduler.h>
#include <srvros/usb_storage.h>
#include <srvros/vfs.h>
#include <srvros/timer.h>
#include <stddef.h>
#include <stdint.h>

static struct block_device *active, *parked;
static char active_uuid[9];
static bool failed;
static bool comparison_poisoned;
static uint64_t mount_generation, hold_serial;
static struct {
    uint64_t generation;
    struct block_device *volume, *parent;
} sleep_park;
static struct {
    uint64_t token, generation;
    struct block_device *volume, *parent;
} mount_hold;
static struct {
    bool open, poisoned;
    struct block_device *volume,*parent;
    block_write_fn write;
    block_flush_fn flush;
    uint64_t offset, claim;
    uint8_t buffer[4096];
} scratch;


struct scope { uint64_t flags; bool services; };
static bool begin(struct scope *scope) {
#ifdef SRVROS_WORKSPACE_HOST_TEST
    scope->flags = 0;
#else
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(scope->flags) : : "memory");
#endif
    scope->services = scheduler_io_begin();
    return scope->services || !scheduler_io_active();
}
static void end(struct scope *scope) {
    if (scope->services) scheduler_io_end();
#ifndef SRVROS_WORKSPACE_HOST_TEST
    if (scope->flags & (1ull << 9)) __asm__ volatile("sti" : : : "memory");
#endif
}
static bool parse_uuid(const char *text, char compact[9], uint32_t *serial) {
    if (!text) return false;
    unsigned n = 0;
    *serial = 0;
    for (unsigned i = 0; text[i]; i++) {
        char c = text[i];
        if (i == 4 && c == '-') continue;
        if (n == 8) return false;
        if (c >= 'A' && c <= 'F') c += 'a' - 'A';
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
        compact[n++] = c;
        *serial = *serial * 16 + (c <= '9' ? c - '0' : c - 'a' + 10);
    }
    compact[n] = 0;
    return n == 8;
}
static struct block_device *find_volume(uint32_t serial, struct block_device *only_disk) {
    struct block_device *found = NULL;
    for (uint64_t i = 0; i < BLOCK_MAX_DEVICES; i++) {
        struct block_device *device = block_device_at(i);
        if (!device || !usb_storage_is_device(device)) continue;
        if (only_disk && block_parent(device) != only_disk) return NULL;
        uint8_t b[512];
        if (!block_read(device, 0, b, sizeof(b))) continue;
        static const char magic[] = "EXFAT   ";
        bool valid = b[510] == 0x55 && b[511] == 0xaa;
        for (unsigned j = 0; j < 8; j++) valid = valid && b[3 + j] == magic[j];
        uint32_t id = b[100] | (uint32_t)b[101] << 8 | (uint32_t)b[102] << 16 | (uint32_t)b[103] << 24;
        if (!valid || id != serial) continue;
        if (found) return NULL;
        found = device;
    }
    return found;
}
static bool marker_valid(const char uuid[9]) {
    const struct vfs_node *dir = vfs_lookup("/work/srvros-work");
    const struct vfs_node *node = vfs_lookup("/work/srvros-work/.workspace");
    char expected[] = "SRVROS-WORKSPACE-V1 00000000\n";
    for (unsigned i = 0; i < 8; i++) expected[sizeof("SRVROS-WORKSPACE-V1 ") - 1 + i] = uuid[i];
    if (!dir || dir->type != VFS_NODE_DIRECTORY || !node || node->type != VFS_NODE_FILE ||
        node->size != sizeof(expected) - 1) return false;
    const uint8_t *data;
    uint64_t size;
    if (!vfs_read_all(node, &data, &size)) return false;
    bool ok = size == sizeof(expected) - 1;
    for (unsigned i = 0; ok && i < size; i++) ok = data[i] == (uint8_t)expected[i];
    vfs_release_data(node, data);
    return ok;
}
bool workspace_references_disk(struct block_device *root) {
    return root && (block_parent(active)==root || block_parent(parked)==root);
}

bool workspace_active(void) { return active != NULL; }
/* Metadata only, CPU0. Unlike begin(), these never enter a storage scope or
 * yield: a file worker may use the pinned mount concurrently with its owner. */
static uint64_t hold_lock(void) {
    uint64_t flags=0;
#ifndef SRVROS_WORKSPACE_HOST_TEST
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) : : "memory");
#endif
    return flags;
}
static void hold_unlock(uint64_t flags) {
#ifndef SRVROS_WORKSPACE_HOST_TEST
    if(flags&(1ull<<9))__asm__ volatile("sti" : : : "memory");
#else
    (void)flags;
#endif
}

bool workspace_suspend_ready(void) {
    uint64_t flags = hold_lock();
    struct block_device *parent = block_parent(active);
    bool ready = !mount_hold.token && !workspace_image_busy() && !scratch.open &&
        !scratch.poisoned && !comparison_poisoned && !scheduler_io_active() &&
        (!active || (!failed && parent && block_claim_available(parent, active) &&
            fs_is_writable("/work") && !process_has_open_vfs_prefix("/work")));
    hold_unlock(flags);
    return ready;
}
static bool hold_matches(uint64_t token) {
    return token && token==mount_hold.token && active && active==mount_hold.volume &&
        mount_generation==mount_hold.generation && block_parent(active)==mount_hold.parent;
}
uint64_t workspace_mount_hold_acquire(void) {
    uint64_t flags=hold_lock(),token=0;
    struct block_device *parent=block_parent(active);
    if(!mount_hold.token && hold_serial!=UINT64_MAX && active && parent && !failed &&
       !scheduler_io_active() && !workspace_image_busy() && !scratch.open && !scratch.poisoned &&
       active->write && parent->write && parent->flush && fs_is_writable("/work")) {
        token=++hold_serial;
        mount_hold.token=token;mount_hold.generation=mount_generation;
        mount_hold.volume=active;mount_hold.parent=parent;
    }
    hold_unlock(flags);return token;
}
bool workspace_mount_hold_valid(uint64_t token) {
    uint64_t flags=hold_lock();bool ok=hold_matches(token);hold_unlock(flags);return ok;
}
bool workspace_mount_hold_release(uint64_t token) {
    uint64_t flags=hold_lock();bool ok=hold_matches(token);
    if(ok){
        mount_hold.token=0;mount_hold.generation=0;mount_hold.volume=NULL;mount_hold.parent=NULL;
        /* Mount/generation/parent cannot change while held. Publish the only
         * legal invalidation before waking any sleeping session supervisor. */
        process_wait_notify();
    }
    hold_unlock(flags);return ok;
}
bool workspace_mount_held(void) {
    uint64_t flags=hold_lock();bool held=mount_hold.token!=0;hold_unlock(flags);return held;
}
/* CPU0 diagnostic admission only; no mount or I/O side effects. The caller must
 * keep the workspace unmounted and must not enable writes during the lease. */
struct block_device *workspace_parked_device(void) {
    struct block_device *parent=block_parent(parked);
    return !active && !failed && !comparison_poisoned && parked && parent && block_device_online(parked) &&
        usb_storage_is_device(parked) && !parked->write && !parent->write &&
        !parent->flush ? parked : NULL;
}

void workspace_status(void) {
    if (!active) console_write("workspace: not mounted\n");
    else console_printf("workspace: UUID=%s path=/work/srvros-work state=%s\n",
        active_uuid, failed || !fs_is_writable("/work") ? "write-failed" : "ready");
}
bool workspace_sleep_parked(uint64_t generation) {
    return generation && generation == sleep_park.generation && generation == mount_generation &&
        sleep_park.volume && workspace_parked_device() == sleep_park.volume &&
        block_parent(sleep_park.volume) == sleep_park.parent && block_device_online(sleep_park.parent) &&
        !scratch.open && !scratch.poisoned && !workspace_image_busy();
}

uint64_t workspace_sleep_park(void) {
    if (!active || sleep_park.generation || mount_generation == UINT64_MAX ||
        !workspace_suspend_ready()) return 0;
    uint64_t generation = mount_generation;
    struct block_device *volume = active, *parent = block_parent(volume);
    if (!workspace_unmount()) return 0;
    sleep_park.generation = generation;
    sleep_park.volume = volume;
    sleep_park.parent = parent;
    return workspace_sleep_parked(generation) ? generation : 0;
}

/* CPU0, before exposing a replacement transport. Only the parked
 * partition is eligible. Discard cached data on both sides of the test. */
bool workspace_sleep_inspect(struct block_device *parent, bool (*check)(void)) {
    uint64_t ticket = sleep_park.generation;
    struct block_device *volume = sleep_park.volume;
    char compact[9];
    uint32_t serial;
    if (!parent || parent != sleep_park.parent || !workspace_sleep_parked(ticket) ||
        volume->flush || scheduler_io_active() || !parse_uuid(active_uuid, compact, &serial) ||
        !block_claim_available(parent, NULL) || vfs_lookup("/work")) return false;
    block_forget(parent);
    bool ok = false;
    if (find_volume(serial, parent) == volume && workspace_sleep_parked(ticket) &&
        exfat_mount_inspection("/work", volume)) {
        bool valid = !fs_is_writable("/work") && marker_valid(compact) && (!check || check());
        ok = fs_unmount("/work") && valid && !vfs_lookup("/work") &&
            block_claim_available(parent, NULL) && workspace_sleep_parked(ticket);
    }
    block_forget(parent);
    return ok;
}

static bool mount_checked(const char *uuid, uint64_t generation) {
    char compact[9]; uint32_t serial;
    if (!parse_uuid(uuid, compact, &serial)) { console_write("workspace: invalid UUID\n"); return false; }
    struct scope scope;
    if (!begin(&scope)) { end(&scope); return false; }
    bool ok = false;
    if (mount_hold.token || mount_generation==UINT64_MAX || workspace_image_busy() || scratch.open || scratch.poisoned || comparison_poisoned || active || vfs_lookup("/work")) { console_write("workspace: /work is busy\n"); goto out; }
    if (generation != sleep_park.generation) goto out;
    if (generation) {
        if (!workspace_sleep_parked(generation)) goto out;
        /* Bypass stale cached boot sectors and exFAT metadata on resume. */
        block_forget(sleep_park.parent);
    }
    struct block_device *device = find_volume(serial, NULL);
    struct block_device *parent = block_parent(device);
    if (!device || !parent || parent->write) {
        console_write("workspace: USB volume absent, ambiguous or already writable\n"); goto out;
    }
    if (generation && (device != sleep_park.volume || parent != sleep_park.parent)) goto out;
    if (!fs_mount_block(fs_driver_named("exfat"), "/work", device, FS_NORMAL)) goto out;
    if (!marker_valid(compact) || (generation && !workspace_sleep_parked(generation))) {
        console_write("workspace: prepared marker missing or invalid\n");
        fs_unmount("/work"); goto out;
    }
    bool enabled = usb_storage_enable_volume_writes(device);
    if (!enabled || !fs_is_writable("/work")) {
        console_write(enabled ? "workspace: filesystem refused writes after USB enable; check it offline\n" :
                                "workspace: USB write enable refused; check device and claims\n");
        usb_storage_disable_volume_writes(device); fs_unmount("/work"); goto out;
    }
    active = device; parked = NULL; failed = false;
    sleep_park.generation = 0;
    sleep_park.volume = sleep_park.parent = NULL;
    mount_generation++;
    for (unsigned i = 0; i < 9; i++) active_uuid[i] = compact[i];
    console_write("workspace: ready at /work/srvros-work\n");
    console_write("workspace: type 'workspace shell' to open your saved environment\n");
    ok = true;
out:
    end(&scope); return ok;
}
bool workspace_mount(const char *uuid) {
    return mount_checked(uuid, 0);
}

bool workspace_sleep_reopen(uint64_t generation) {
    return generation && mount_checked(active_uuid, generation);
}

/* Isolated boot probe only. Revoke write authority before readback.
 * Never reuse a ticket, even if the diagnostic writer reports failure. */
uint64_t workspace_sleep_commit(struct block_device *parent, bool (*write)(void), bool (*verify)(void)) {
    uint64_t ticket = sleep_park.generation;
    if (!parent || parent != sleep_park.parent || !write || !verify ||
        !scheduler_s3_parked() || !workspace_sleep_parked(ticket) ||
        !workspace_sleep_reopen(ticket)) return 0;
    bool saved = write();
    uint64_t next = workspace_sleep_park();
    return saved && next > ticket && scheduler_s3_parked() &&
        workspace_sleep_inspect(parent, verify) ? next : 0;
}

static bool flush_locked(bool process_files) {
    if (!active || failed) return false;
    struct block_device *parent = block_parent(active);
    if ((process_files && process_file_sync_all() < 0) || !fs_is_writable("/work") ||
        !parent || !parent->flush || !parent->flush(parent)) {
        failed = true; console_write("workspace: flush failed; remains mounted\n"); return false;
    }
    return true;
}
static bool sync_locked(void) { return flush_locked(true); }
bool workspace_sync(void) {
    struct scope scope;
    if (!begin(&scope)) { end(&scope); return false; }
    bool ok = sync_locked();
    if (ok) console_write("workspace: flushed\n");
    end(&scope); return ok;
}
bool workspace_flush_committed(void) {
    struct scope scope;
    if (!begin(&scope)) { end(&scope); return false; }
    bool ok = flush_locked(false);
    end(&scope); return ok;
}
bool workspace_unmount(void) {
    struct scope scope;
    if (!begin(&scope)) { end(&scope); return false; }
    bool ok = false;
    if (!active) { console_write("workspace: not mounted\n"); goto out; }
    if (mount_hold.token) { console_write("workspace: busy; mounted lifetime is held\n"); goto out; }
    if (process_has_open_vfs_prefix("/work")) { console_write("workspace: busy; close files first\n"); goto out; }
    if (!block_claim_available(block_parent(active),active) || !sync_locked()) goto out;
    if (!fs_unmount("/work") || !usb_storage_disable_volume_writes(active)) {
        failed = true; goto out;
    }
    parked = active; active = NULL; failed = false;
    console_write("workspace: unmounted; USB writes disabled\n");
    ok = true;
out:
    end(&scope); return ok;
}
/* All filesystem work precedes the lease. During the lease there are no public
 * write callbacks, mounted nodes, allocation updates or mutable extent inputs. */
bool workspace_scratch_prepare(void) {
    struct scope scope;
    if(!begin(&scope)){end(&scope);return false;}
    bool ok=false;
    if(mount_hold.token||scratch.open||scratch.poisoned||comparison_poisoned||!active||failed||
       !block_claim_available(block_parent(active),active)||process_has_open_vfs_prefix("/work"))goto out;
    char path[]="/work/srvros-work/battery-io-0000000000000000.bin";
    uint64_t nonce=timer_monotonic_us();
    for(unsigned i=0;i<16;i++)path[sizeof("/work/srvros-work/battery-io-")-1+i]="0123456789abcdef"[(nonce>>(60-i*4))&15];
    if(vfs_lookup(path))goto out; /* Never overwrite an existing file. */
    for(unsigned i=0;i<4096;i++)scratch.buffer[i]=(uint8_t)i;
    if(!fs_write_file(path,scratch.buffer,4096)||!sync_locked())goto out;
    struct block_device *volume=NULL,*parent=NULL;
    uint64_t offset,raw;
    if(!exfat_scratch_range(path,&volume,&offset)||volume!=active||
       !block_raw_range(volume,offset,4096,&parent,&raw)||!parent->write||!parent->flush||
       raw%parent->block_size||4096%parent->block_size)goto out;
    block_write_fn write=parent->write;block_flush_fn flush=parent->flush;
    if(!workspace_unmount()||workspace_parked_device()!=volume)goto out;
    scratch.claim=block_claim_raw(parent,NULL);
    if(!scratch.claim)goto out;
    scratch.volume=volume;scratch.parent=parent;scratch.offset=raw;
    scratch.write=write;scratch.flush=flush;scratch.open=true;
    block_forget(parent);
    console_printf("workspace-scratch: prepared path=%s raw_offset=%u bytes=4096; unmounted=yes aliases=revoked\n",path,raw);
    ok=true;
out:
    end(&scope);return ok;
}
bool workspace_scratch_ready(void) {
    return scratch.open&&!scratch.poisoned&&workspace_parked_device()==scratch.volume;
}
bool workspace_scratch_cycle(const uint8_t data[4096]) {
    struct scope scope;
    if(!begin(&scope)){end(&scope);return false;}
    bool ok=false;
    if(!data||!scratch.open||scratch.poisoned||workspace_parked_device()!=scratch.volume)goto out;
    struct block_device *d=scratch.parent;
    ok=scratch.write(d,scratch.offset,data,4096)&&scratch.flush(d)&&
        d->read(d,scratch.offset,scratch.buffer,4096);
    for(unsigned i=0;ok&&i<4096;i++)ok=data[i]==scratch.buffer[i];
    if(!ok)scratch.poisoned=true;
    /* Even a failed write may have modified a prefix. Invalidate every alias. */
    block_forget(d);
out:
    end(&scope);return ok;
}
bool workspace_scratch_end(void) {
    struct scope scope;
    if(!begin(&scope)){end(&scope);return false;}
    bool ok=scratch.open&&!scratch.poisoned&&workspace_parked_device()==scratch.volume;
    if(scratch.open)block_forget(scratch.parent);
    if(!ok)scratch.poisoned=true;
    if(scratch.claim && !scratch.poisoned) {block_claim_release(scratch.claim);scratch.claim=0;}
    scratch.open=false;scratch.write=NULL;scratch.flush=NULL;
    scratch.volume=NULL;scratch.parent=NULL;
    console_printf("workspace-scratch: revoked clean=%s\n",ok?"yes":"NO");
    end(&scope);return ok;
}

#if !defined(SRVROS_WORKSPACE_HOST_TEST) || defined(SRVROS_STORAGE_COMPARE_HOST_TEST)
#include "storage_compare.inc"
#else
bool workspace_storage_compare(void) {return false;}
bool workspace_storage_compare_trace(void) {return false;}
#endif

void workspace_boot(const char *cmdline) {
    static const char key[] = "srvros.workspace-volume=";
    char uuid[10]; unsigned matches = 0;
    for (const char *p = cmdline; p && *p;) {
        while (*p == ' ' || *p == '\t' || *p == '\n') p++;
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
        unsigned i = 0;
        while (i < sizeof(key) - 1 && start + i < p && start[i] == key[i]) i++;
        if (i != sizeof(key) - 1) continue;
        if (++matches != 1 || p - start - i != 8) {
            console_write("workspace: invalid boot option\n"); return;
        }
        for (unsigned j = 0; j < 8; j++) uuid[j] = start[i + j];
        uuid[8] = 0;
    }
    if (matches == 1) workspace_mount(uuid);
}
