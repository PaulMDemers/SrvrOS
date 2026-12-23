/* Trusted, self-contained x86-64 ET_DYN modules for statically linked hosts.
 * No search paths, implicit imports, constructors or executable stack. */
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define DL_PAGE 4096u
#define DL_MAX_SIZE (4u * 1024u * 1024u)
#define DL_MAX_PHDR 32
#define DL_MAX_SYMBOLS 4096
#define DL_MAX_RELA 4096
#define DL_MAX_MODULES 16

/* These types and constants are private to this subset of the ELF ABI. */
enum {
    DL_R = 4, DL_W = 2, DL_X = 1,
    DL_EH_FRAME = 0x6474e550, DL_STACK = 0x6474e551, DL_RELRO = 0x6474e552,
    DL_PROPERTY = 0x6474e553,
    DL_HASH = 4, DL_STRTAB, DL_SYMTAB, DL_RELA, DL_RELASZ, DL_RELAENT,
    DL_STRSZ, DL_SYMENT, DL_SONAME = 14,
    DL_GNU_HASH = 0x6ffffef5, DL_RELACOUNT = 0x6ffffff9
};
struct dl_dynamic { uint64_t tag, value; };
struct dl_rela { uint64_t offset, info; int64_t addend; };
struct dl_symbol {
    uint32_t name;
    uint8_t info, other;
    uint16_t section;
    uint64_t value, size;
};

struct module {
    void *handle;
    unsigned references;
    char *path;
    unsigned char *base;
    size_t size;
    const char *strings;
    const unsigned char *symbols;
    unsigned count;
};

struct layout {
    Elf64_Phdr ph[DL_MAX_PHDR];
    unsigned count;
    const Elf64_Phdr *dynamic, *relro;
    size_t size;
};

static struct module modules[DL_MAX_MODULES];
static uintptr_t serial;
static pthread_mutex_t module_lock = PTHREAD_MUTEX_INITIALIZER;

/* A pending error is a static string, so thread teardown needs no destructor.
 * The native bootstrap compiler uses pthread keys for per-thread storage. */
static pthread_key_t error_key;
static int key_ready;

static int ensure_error_key(void) {
    /* Key exhaustion is transient. A later call can retry after a release. */
    pthread_mutex_lock(&module_lock);
    int status = key_ready ? 0 : pthread_key_create(&error_key, NULL);
    if (!status) key_ready = 1;
    pthread_mutex_unlock(&module_lock);
    return status;
}

static void set_dlerror(int code, const char *message) {
    if (!ensure_error_key()) pthread_setspecific(error_key, message);
    errno = code;
}

char *dlerror(void) {
    int key_status = ensure_error_key();
    if (key_status) {
        errno = key_status;
        return NULL;
    }
    char *message = pthread_getspecific(error_key);
    if (message) pthread_setspecific(error_key, NULL);
    return message;
}

static size_t page_start(size_t n) { return n & ~(size_t)(DL_PAGE - 1); }
static size_t page_end(size_t n) { return page_start(n + DL_PAGE - 1); }

static int within(uint64_t offset, uint64_t length, uint64_t limit) {
    return offset <= limit && length <= limit - offset;
}

/* A virtual range must lie entirely inside a single segment. In particular,
 * padding, gaps and zero-fill cannot serve as file-backed metadata. */
static const Elf64_Phdr *segment(const struct layout *layout, uint64_t address,
                                 uint64_t length, int backed) {
    for (unsigned i = 0; i < layout->count; ++i) {
        const Elf64_Phdr *p = &layout->ph[i];
        if (p->p_type == PT_LOAD && address >= p->p_vaddr &&
            within(address - p->p_vaddr, length, backed ? p->p_filesz : p->p_memsz))
            return p;
    }
    return NULL;
}

static int read_layout(const unsigned char *file, size_t size, struct layout *layout) {
    Elf64_Ehdr h;
    if (size < sizeof(h)) return -1;
    memcpy(&h, file, sizeof(h));
    if (memcmp(h.e_ident, "\177ELF\002\001\001", 7) || h.e_type != 3 || h.e_machine != 62 ||
        h.e_version != 1 || h.e_ehsize != sizeof(h) || h.e_phentsize != sizeof(Elf64_Phdr) ||
        !h.e_phnum || h.e_phnum > DL_MAX_PHDR ||
        !within(h.e_phoff, h.e_phnum * sizeof(Elf64_Phdr), size)) return -1;

    layout->count = h.e_phnum;
    memcpy(layout->ph, file + h.e_phoff, h.e_phnum * sizeof(Elf64_Phdr));
    int executable = 0;
    for (unsigned i = 0; i < layout->count; ++i) {
        const Elf64_Phdr *p = &layout->ph[i];
        switch (p->p_type) {
        case PT_NULL: case PT_NOTE: case PT_PHDR: case DL_EH_FRAME: case DL_PROPERTY:
            continue;
        case DL_STACK:
            if (p->p_flags & DL_X) return -1;
            continue;
        case PT_DYNAMIC:
            if (layout->dynamic || !p->p_filesz || p->p_memsz != p->p_filesz ||
                p->p_filesz % sizeof(struct dl_dynamic) ||
                p->p_filesz > 256 * sizeof(struct dl_dynamic)) return -1;
            layout->dynamic = p;
            continue;
        case DL_RELRO:
            if (layout->relro) return -1;
            layout->relro = p;
            continue;
        case PT_LOAD:
            break;
        default:
            return -1;
        }
        if (p->p_filesz > p->p_memsz || !within(p->p_offset, p->p_filesz, size) ||
            !within(p->p_vaddr, p->p_memsz, DL_MAX_SIZE) ||
            p->p_align > DL_PAGE || (p->p_align & (p->p_align - 1)) ||
            (p->p_vaddr % DL_PAGE != p->p_offset % DL_PAGE) ||
            (p->p_flags != DL_R && p->p_flags != (DL_R | DL_X) &&
             p->p_flags != (DL_R | DL_W))) return -1;
        if (!p->p_memsz) continue;
        size_t start = page_start(p->p_vaddr), end = page_end(p->p_vaddr + p->p_memsz);
        for (unsigned j = 0; j < i; ++j) {
            const Elf64_Phdr *q = &layout->ph[j];
            if (q->p_type == PT_LOAD && q->p_memsz &&
                start < q->p_vaddr + q->p_memsz && q->p_vaddr < end) return -1;
        }
        if (end > layout->size) layout->size = end;
        if ((p->p_flags & DL_X) && p->p_filesz) executable = 1;
    }

    const Elf64_Phdr *d = layout->dynamic, *r = layout->relro;
    if (!executable || !d) return -1;
    const Elf64_Phdr *p = segment(layout, d->p_vaddr, d->p_filesz, 1);
    if (!p || d->p_offset != p->p_offset + (d->p_vaddr - p->p_vaddr)) return -1;
    if (r) {
        p = segment(layout, r->p_vaddr, r->p_memsz, 0);
        if (!p || !(p->p_flags & DL_W) || !r->p_memsz ||
            (r->p_vaddr + r->p_memsz) % DL_PAGE) return -1;
    }
    return 0;
}

static int readonly_table(const struct layout *layout, uint64_t address, uint64_t size) {
    const Elf64_Phdr *p = segment(layout, address, size, 1);
    return p && !(p->p_flags & DL_W);
}

static int exported(const struct dl_symbol *s) {
    return (s->info == 0x12 || s->info == 0x22) && !(s->other & 3);
}

static int load_symbols(struct module *m, const struct layout *layout, const uint64_t *tags) {
    uint32_t hash[2];
    if (tags[DL_SYMENT] != sizeof(struct dl_symbol) || !tags[DL_STRSZ] ||
        !readonly_table(layout, tags[DL_HASH], sizeof(hash)) ||
        !readonly_table(layout, tags[DL_STRTAB], tags[DL_STRSZ])) return -1;

    /* DT_HASH.nchain counts the symbols. Use bounded linear lookup rather
     * than chasing chain indices supplied by a file. */
    memcpy(hash, m->base + tags[DL_HASH], sizeof(hash));
    if (!hash[0] || !hash[1] || hash[1] > DL_MAX_SYMBOLS ||
        !readonly_table(layout, tags[DL_HASH], 4 * (2ull + hash[0] + hash[1])) ||
        !readonly_table(layout, tags[DL_SYMTAB], hash[1] * sizeof(struct dl_symbol))) return -1;
    m->count = hash[1];
    m->symbols = m->base + tags[DL_SYMTAB];
    m->strings = (const char *)m->base + tags[DL_STRTAB];
    static const struct dl_symbol undefined = {0};
    if (m->strings[0] || m->strings[tags[DL_STRSZ] - 1] ||
        memcmp(m->symbols, &undefined, sizeof(undefined))) return -1;
    for (unsigned i = 1; i < m->count; ++i) {
        struct dl_symbol s;
        memcpy(&s, m->symbols + i * sizeof(s), sizeof(s));
        if (!s.section || s.name >= tags[DL_STRSZ] || (s.info & 15) > 4) return -1;
        if (exported(&s)) {
            const Elf64_Phdr *p = segment(layout, s.value, s.size ? s.size : 1, 1);
            if (!p || !(p->p_flags & DL_X) || s.section >= 0xff00 || !m->strings[s.name])
                return -1;
        }
    }
    return 0;
}

static int relocate(struct module *m, const struct layout *layout) {
    uint64_t tags[DL_SYMENT + 1] = {0}, relative_count = 0;
    unsigned seen = 0;
    const Elf64_Phdr *d = layout->dynamic;
    size_t pos;
    for (pos = 0; pos < d->p_filesz; pos += sizeof(struct dl_dynamic)) {
        struct dl_dynamic entry;
        memcpy(&entry, m->base + d->p_vaddr + pos, sizeof(entry));
        if (!entry.tag) break;
        if (entry.tag >= DL_HASH && entry.tag <= DL_SYMENT) {
            if (seen & (1u << entry.tag)) return -1;
            seen |= 1u << entry.tag;
            tags[entry.tag] = entry.value;
        } else if (entry.tag == DL_RELACOUNT) {
            relative_count = entry.value;
        } else if (entry.tag != DL_SONAME && entry.tag != DL_GNU_HASH) {
            /* Allow SONAME and a supplemental GNU hash. No dependencies,
             * PLT, init/fini routines, text relocations or symbol versions. */
            return -1;
        }
    }
    if (pos == d->p_filesz || !tags[DL_HASH] || !tags[DL_SYMTAB] || !tags[DL_STRTAB] ||
        load_symbols(m, layout, tags)) return -1;
    uint64_t bytes = tags[DL_RELASZ];
    /* TinyCC emits a complete RELA triple with zero address and length
     * when there is nothing to relocate. GNU ld may omit it entirely. */
    if (!bytes && !tags[DL_RELA] && !relative_count &&
        (!tags[DL_RELAENT] || tags[DL_RELAENT] == sizeof(struct dl_rela))) return 0;
    if (!bytes || !tags[DL_RELA] ||
        tags[DL_RELAENT] != sizeof(struct dl_rela) || bytes % sizeof(struct dl_rela) ||
        bytes > DL_MAX_RELA * sizeof(struct dl_rela) ||
        relative_count > bytes / sizeof(struct dl_rela) ||
        !readonly_table(layout, tags[DL_RELA], bytes)) return -1;

    for (pos = 0; pos < bytes; pos += sizeof(struct dl_rela)) {
        struct dl_rela r;
        memcpy(&r, m->base + tags[DL_RELA] + pos, sizeof(r));
        const Elf64_Phdr *p = segment(layout, r.offset, sizeof(uint64_t), 0);
        /* R_X86_64_RELATIVE, symbol zero, aligned writable destination. */
        if (r.info != 8 || !p || !(p->p_flags & DL_W) || r.offset % 8 ||
            (r.offset < d->p_vaddr + d->p_filesz && d->p_vaddr < r.offset + 8) ||
            r.addend < 0 || !segment(layout, r.addend, 1, 0)) return -1;
        uintptr_t value = (uintptr_t)(m->base + r.addend);
        memcpy(m->base + r.offset, &value, sizeof(value));
    }
    return 0;
}

/* Only the loader owns this reservation. Leave holes inaccessible and
 * publish no handle until every permission transition has succeeded. */
static int map_module(struct module *m, const unsigned char *file, size_t length) {
    struct layout layout = {0};
    if (read_layout(file, length, &layout)) return ENOEXEC;
    m->size = layout.size;
    m->base = mmap(NULL, m->size, PROT_NONE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (m->base == MAP_FAILED) return errno;

    int error = 0;
    for (unsigned i = 0; i < layout.count; ++i) {
        const Elf64_Phdr *p = &layout.ph[i];
        if (p->p_type != PT_LOAD || !p->p_memsz) continue;
        size_t start = page_start(p->p_vaddr);
        if (mprotect(m->base + start, p->p_vaddr + p->p_memsz - start,
                     PROT_READ | PROT_WRITE)) {
            error = errno;
            goto fail;
        }
        /* Anonymous pages supply the zero-filled tail, including BSS. */
        memcpy(m->base + p->p_vaddr, file + p->p_offset, p->p_filesz);
    }
    if (relocate(m, &layout)) {
        error = ENOEXEC;
        goto fail;
    }
    for (unsigned i = 0; i < layout.count; ++i) {
        const Elf64_Phdr *p = &layout.ph[i];
        if (p->p_type != PT_LOAD || !p->p_memsz || (p->p_flags & DL_W)) continue;
        size_t start = page_start(p->p_vaddr);
        int flags = PROT_READ | ((p->p_flags & DL_X) ? PROT_EXEC : 0);
        if (mprotect(m->base + start, p->p_vaddr + p->p_memsz - start, flags)) {
            error = errno;
            goto fail;
        }
    }
    if (layout.relro) {
        const Elf64_Phdr *r = layout.relro;
        size_t start = page_start(r->p_vaddr);
        if (mprotect(m->base + start, r->p_vaddr + r->p_memsz - start, PROT_READ)) {
            error = errno;
            goto fail;
        }
    }
    return 0;
fail:
    /* Retain a failed rollback as an unpublished slot for later cleanup. */
    if (!munmap(m->base, m->size)) m->base = NULL;
    return error;
}

static int load_file(struct module *m, const char *path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return errno;
    struct stat st;
    int error = 0;
    unsigned char *file = NULL;
    if (fstat(fd, &st)) error = errno;
    else if (!S_ISREG(st.st_mode) || st.st_size <= 0) error = ENOEXEC;
    else if (st.st_size > DL_MAX_SIZE) error = EFBIG;
    else if (!(file = malloc((size_t)st.st_size))) error = ENOMEM;
    else {
        size_t size = (size_t)st.st_size;
        for (size_t pos = 0; pos < size;) {
            ssize_t count = read(fd, file + pos, size - pos);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) {
                error = count ? errno : ENOEXEC;
                break;
            }
            pos += (size_t)count;
        }
    }
    if (close(fd) && !error) error = errno;
    if (!error) error = map_module(m, file, (size_t)st.st_size);
    free(file);
    return error;
}

static struct module *find_handle(void *handle) {
    for (unsigned i = 0; i < DL_MAX_MODULES; ++i)
        if (modules[i].handle == handle && handle) return &modules[i];
    return NULL;
}

void *dlopen(const char *filename, int flags) {
    if (!filename || filename[0] != '/' || flags != (RTLD_NOW | RTLD_LOCAL)) {
        set_dlerror(ENOSYS, "expected absolute module path and RTLD_NOW | RTLD_LOCAL");
        return NULL;
    }
    if (strnlen(filename, PATH_MAX) == PATH_MAX) {
        set_dlerror(ENAMETOOLONG, "module path too long");
        return NULL;
    }
    pthread_mutex_lock(&module_lock);
    struct module *slot = NULL;
    int error = 0;
    for (unsigned i = 0; i < DL_MAX_MODULES; ++i) {
        struct module *m = &modules[i];
        if (!m->handle) {
            if (m->base && munmap(m->base, m->size)) continue;
            m->base = NULL;
            slot = m;
        }
        else if (!strcmp(m->path, filename)) {
            slot = m;
            break;
        }
    }
    if (!slot) error = EMFILE;
    else if (slot->handle) {
        if (slot->references == UINT_MAX) error = EOVERFLOW;
        else ++slot->references;
    } else if (serial == UINTPTR_MAX) error = EOVERFLOW;
    else if (!(slot->path = strdup(filename))) error = ENOMEM;
    else {
        error = load_file(slot, filename);
        if (error) {
            free(slot->path);
            if (slot->base == MAP_FAILED) slot->base = NULL;
            *slot = (struct module){.base = slot->base, .size = slot->size};
        } else {
            /* Never dereference caller-supplied handles or recycle a token. */
            slot->handle = (void *)++serial;
            slot->references = 1;
        }
    }
    void *handle = error ? NULL : slot->handle;
    pthread_mutex_unlock(&module_lock);
    if (error) set_dlerror(error, error == ENOEXEC ? "unsupported or invalid shared object" :
                                                   "cannot open shared object");
    return handle;
}

void *dlsym(void *handle, const char *symbol) {
    if (!handle) {
        set_dlerror(ENOSYS, "global symbol lookup is unsupported");
        return NULL;
    }
    pthread_mutex_lock(&module_lock);
    struct module *m = find_handle(handle);
    void *result = NULL;
    if (m && symbol && *symbol) {
        for (unsigned i = 1; i < m->count; ++i) {
            struct dl_symbol s;
            memcpy(&s, m->symbols + i * sizeof(s), sizeof(s));
            if (exported(&s) && !strcmp(m->strings + s.name, symbol)) {
                result = m->base + s.value;
                break;
            }
        }
    }
    pthread_mutex_unlock(&module_lock);
    if (!result) set_dlerror(m ? ENOENT : EBADF, m ? "module function not found" : "invalid module handle");
    return result;
}

int dlclose(void *handle) {
    pthread_mutex_lock(&module_lock);
    struct module *m = find_handle(handle);
    int error = 0;
    if (!m) error = handle ? EBADF : ENOSYS;
    else if (m->references > 1) --m->references;
    else if (munmap(m->base, m->size)) error = errno;
    else {
        free(m->path);
        memset(m, 0, sizeof(*m));
    }
    pthread_mutex_unlock(&module_lock);
    if (error) set_dlerror(error, m ? "cannot unmap shared object" : "invalid module handle");
    return error ? -1 : 0;
}

int dladdr(const void *addr, Dl_info *info) {
    if (addr == 0 || info == 0) {
        return 0;
    }
    info->dli_fname = "srvros";
    info->dli_fbase = 0;
    info->dli_sname = 0;
    info->dli_saddr = 0;
    return 1;
}
