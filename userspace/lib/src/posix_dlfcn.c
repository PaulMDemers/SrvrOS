/* The native bootstrap compiler uses the self-contained sibling loader. */
#if !defined(__TINYC__) && !defined(SRVROS_BOOTSTRAP_LOADER)
#include "sdk_loader.inc"
#else
/* Trusted x86-64 ET_DYN modules for statically linked hosts. Resolve
 * sibling libraries eagerly, without host exports or system search paths. */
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
    DL_NEEDED = 1, DL_PLTRELSZ, DL_PLTGOT, DL_HASH, DL_STRTAB, DL_SYMTAB,
    DL_RELA, DL_RELASZ, DL_RELAENT,
    DL_STRSZ, DL_SYMENT, DL_SONAME = 14,
    DL_PLTREL = 20, DL_JMPREL = 23, DL_BIND_NOW, DL_FLAGS = 30,
    DL_GNU_HASH = 0x6ffffef5, DL_RELACOUNT = 0x6ffffff9, DL_FLAGS_1 = 0x6ffffffb,
    DL_ABS64 = 1, DL_GLOB_DAT = 6, DL_JUMP_SLOT, DL_RELATIVE,
    DL_OBJECT = 1, DL_FUNC = 2
};
struct dl_dynamic { uint64_t tag, value; };
struct dl_rela { uint64_t offset, info; int64_t addend; };
struct dl_symbol {
    uint32_t name;
    uint8_t info, other;
    uint16_t section;
    uint64_t value, size;
};

/* The first declared entries form the DT_NEEDED search scope. Extra
 * entries retain providers used for explicit RTLD_GLOBAL bindings. */
struct module_list {
    struct module *items[DL_MAX_MODULES];
    unsigned count;
};

struct module {
    void *handle;
    uintptr_t global_order;
    unsigned references, opens;
    int loading;
    struct module_list dependencies;
    unsigned declared;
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
    uint64_t tags[DL_JMPREL + 1], relative_count;
    uint64_t needed[DL_MAX_MODULES];
    unsigned nneeded;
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

static void read_symbol(const struct module *m, unsigned i, struct dl_symbol *s) {
    memcpy(s, m->symbols + i * sizeof(*s), sizeof(*s));
}

static int visible(const struct dl_symbol *s) {
    unsigned bind = s->info >> 4;
    return (bind == 1 || bind == 2) && !(s->other & 3);
}

static int exported(const struct dl_symbol *s) {
    unsigned type = s->info & 15;
    return s->section && visible(s) && (type == DL_FUNC || type == DL_OBJECT);
}

static int contains(const struct module_list *list, const struct module *m) {
    for (unsigned i = 0; i < list->count; ++i)
        if (list->items[i] == m) return 1;
    return 0;
}

/* Breadth-first, in DT_NEEDED order, with one visit per table slot. The
 * global scope starts with explicitly promoted handles in promotion order. */
static void search_scope(struct module_list *list, struct module *root) {
    list->count = 0;
    if (root) list->items[list->count++] = root;
    else for (unsigned i = 0; i < DL_MAX_MODULES; ++i) {
        struct module *m = &modules[i];
        if (!m->global_order) continue;
        unsigned j = list->count++;
        while (j && list->items[j-1]->global_order > m->global_order) {
            list->items[j] = list->items[j-1];
            --j;
        }
        list->items[j] = m;
    }
    for (unsigned i = 0; i < list->count; ++i) {
        struct module *m = list->items[i];
        for (unsigned j = 0; j < m->declared; ++j) {
            struct module *dep = m->dependencies.items[j];
            if (!contains(list, dep)) list->items[list->count++] = dep;
        }
    }
}

static struct module *lookup(const struct module_list *scope, const char *name,
                             struct dl_symbol *s) {
    for (unsigned j = 0; j < scope->count; ++j) {
        struct module *m = scope->items[j];
        for (unsigned i = 1; i < m->count; ++i) {
            read_symbol(m, i, s);
            if (exported(s) && !strcmp(m->strings + s->name, name)) return m;
        }
    }
    return NULL;
}

static int load_symbols(struct module *m, const struct layout *layout) {
    const uint64_t *tags = layout->tags;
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
        read_symbol(m, i, &s);
        unsigned type = s.info & 15;
        if (s.name >= tags[DL_STRSZ] || type > 4) return -1;
        if (!s.section) {
            if (s.value || type > DL_FUNC || !visible(&s) || !m->strings[s.name]) return -1;
        } else if (exported(&s)) {
            const Elf64_Phdr *p = segment(layout, s.value, s.size ? s.size : 1, type == DL_FUNC);
            if (!p || (type == DL_FUNC && !(p->p_flags & DL_X)) ||
                s.section >= 0xff00 || !m->strings[s.name]) return -1;
        }
    }
    return 0;
}

static int read_dynamic(struct module *m, struct layout *layout) {
    uint64_t *tags = layout->tags;
    unsigned seen = 0;
    const Elf64_Phdr *d = layout->dynamic;
    size_t pos;
    for (pos = 0; pos < d->p_filesz; pos += sizeof(struct dl_dynamic)) {
        struct dl_dynamic entry;
        memcpy(&entry, m->base + d->p_vaddr + pos, sizeof(entry));
        if (!entry.tag) break;
        if (entry.tag == DL_NEEDED) {
            if (layout->nneeded == DL_MAX_MODULES) return -1;
            layout->needed[layout->nneeded++] = entry.value;
        } else if ((entry.tag >= DL_PLTRELSZ && entry.tag <= DL_SYMENT) ||
                   entry.tag == DL_SONAME || entry.tag == DL_PLTREL || entry.tag == DL_JMPREL) {
            if (seen & (1u << entry.tag)) return -1;
            seen |= 1u << entry.tag;
            tags[entry.tag] = entry.value;
        } else if (entry.tag == DL_RELACOUNT) {
            layout->relative_count = entry.value;
        } else if (entry.tag == DL_FLAGS) {
            if (entry.value & ~8ull) return -1;  /* DF_BIND_NOW */
        } else if (entry.tag == DL_FLAGS_1) {
            if (entry.value & ~1ull) return -1;  /* DF_1_NOW */
        } else if (entry.tag != DL_BIND_NOW && entry.tag != DL_GNU_HASH) {
            /* No paths, init/fini routines, text relocations or symbol versions. */
            return -1;
        }
    }
    if (pos == d->p_filesz || !tags[DL_HASH] || !tags[DL_SYMTAB] || !tags[DL_STRTAB] ||
        tags[DL_SONAME] >= tags[DL_STRSZ] || load_symbols(m, layout)) return -1;
    if (tags[DL_PLTGOT]) {
        const Elf64_Phdr *p = segment(layout, tags[DL_PLTGOT], 8, 0);
        if (!p || !(p->p_flags & DL_W)) return -1;
    }
    return 0;
}

struct binding {
    unsigned char *address;
    uint64_t size;
    unsigned type;
};

/* Resolve each import once, even if the module contains many references.
 * The loader never substitutes a null address for an unresolved import. */
static int bind_symbols(struct module *m, struct binding *values) {
    struct module_list local, global;
    search_scope(&local, m);
    search_scope(&global, NULL);
    for (unsigned i = 1; i < m->count; ++i) {
        struct dl_symbol s;
        read_symbol(m, i, &s);
        struct module *provider = m;
        if (!s.section) {
            const char *name = m->strings + s.name;
            unsigned type = s.info & 15;
            provider = lookup(&local, name, &s);
            if (!provider) {
                provider = lookup(&global, name, &s);
                if (!provider) return ENOEXEC;
                if (!contains(&m->dependencies, provider)) {
                    if (provider->references == UINT_MAX) return EOVERFLOW;
                    ++provider->references;
                    m->dependencies.items[m->dependencies.count++] = provider;
                }
            }
            if (type && type != (s.info & 15)) return ENOEXEC;
        } else if (!exported(&s)) continue;
        values[i].address = provider->base + s.value;
        values[i].size = s.size;
        values[i].type = s.info & 15;
    }
    return 0;
}

static int relocate_table(struct module *m, const struct layout *layout,
                          const struct binding *values, uint64_t addr, uint64_t bytes, int plt) {
    const Elf64_Phdr *d = layout->dynamic;
    if (!bytes) return addr ? ENOEXEC : 0;
    if (!addr || bytes % sizeof(struct dl_rela) || !readonly_table(layout, addr, bytes))
        return ENOEXEC;
    for (size_t pos = 0; pos < bytes; pos += sizeof(struct dl_rela)) {
        struct dl_rela r;
        memcpy(&r, m->base + addr + pos, sizeof(r));
        const Elf64_Phdr *p = segment(layout, r.offset, sizeof(uint64_t), 0);
        if (!p || !(p->p_flags & DL_W) || r.offset % 8 ||
            (r.offset < d->p_vaddr + d->p_filesz && d->p_vaddr < r.offset + 8)) return ENOEXEC;
        uint32_t type = (uint32_t)r.info, index = r.info >> 32;
        if (plt && type != DL_JUMP_SLOT) return ENOEXEC;
        if (!plt && pos / sizeof(r) < layout->relative_count && type != DL_RELATIVE)
            return ENOEXEC;
        uintptr_t value;
        if (type == DL_RELATIVE) {
            if (index || r.addend < 0 || !segment(layout, r.addend, 1, 0)) return ENOEXEC;
            value = (uintptr_t)(m->base + r.addend);
        } else {
            if (index >= m->count || !values[index].address) return ENOEXEC;
            const struct binding *b = &values[index];
            if (type == DL_ABS64) {
                if (r.addend && (b->type != DL_OBJECT || r.addend < 0 ||
                                 (uint64_t)r.addend >= b->size)) return ENOEXEC;
            } else if (r.addend || (type != DL_GLOB_DAT &&
                       (type != DL_JUMP_SLOT || b->type != DL_FUNC))) return ENOEXEC;
            value = (uintptr_t)(b->address + r.addend);
        }
        memcpy(m->base + r.offset, &value, sizeof(value));
    }
    return 0;
}

static int relocate(struct module *m, const struct layout *layout) {
    const uint64_t *tags = layout->tags;
    uint64_t bytes = tags[DL_RELASZ], plt = tags[DL_PLTRELSZ];
    /* TinyCC emits a zero-length RELA table for pure code and keeps PLT
     * slots in the main table. GNU ld can use a separate DT_JMPREL. */
    if (bytes > DL_MAX_RELA * sizeof(struct dl_rela) ||
        plt > DL_MAX_RELA * sizeof(struct dl_rela) - bytes ||
        (bytes && tags[DL_RELAENT] != sizeof(struct dl_rela)) ||
        (!bytes && tags[DL_RELAENT] && tags[DL_RELAENT] != sizeof(struct dl_rela)) ||
        layout->relative_count > bytes / sizeof(struct dl_rela) ||
        ((plt || tags[DL_PLTREL]) && tags[DL_PLTREL] != DL_RELA)) return ENOEXEC;
    struct binding *values = calloc(m->count, sizeof(*values));
    if (!values) return ENOMEM;
    int error = bind_symbols(m, values);
    if (!error) error = relocate_table(m, layout, values, tags[DL_RELA], bytes, 0);
    if (!error) error = relocate_table(m, layout, values, tags[DL_JMPREL], plt, 1);
    free(values);
    return error;
}

/* Only the loader owns this reservation. Leave holes inaccessible and
 * publish no handle until every permission transition has succeeded. */
static int map_module(struct module *m, struct layout *layout,
                      const unsigned char *file, size_t length) {
    if (read_layout(file, length, layout)) return ENOEXEC;
    m->size = layout->size;
    m->base = mmap(NULL, m->size, PROT_NONE, MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
    if (m->base == MAP_FAILED) {
        m->base = NULL;
        return errno;
    }
    for (unsigned i = 0; i < layout->count; ++i) {
        const Elf64_Phdr *p = &layout->ph[i];
        if (p->p_type != PT_LOAD || !p->p_memsz) continue;
        size_t start = page_start(p->p_vaddr);
        if (mprotect(m->base + start, p->p_vaddr + p->p_memsz - start,
                     PROT_READ | PROT_WRITE)) return errno;
        /* Anonymous pages supply the zero-filled tail, including BSS. */
        memcpy(m->base + p->p_vaddr, file + p->p_offset, p->p_filesz);
    }
    return read_dynamic(m, layout) ? ENOEXEC : 0;
}

static int seal_module(struct module *m, const struct layout *layout) {
    for (unsigned i = 0; i < layout->count; ++i) {
        const Elf64_Phdr *p = &layout->ph[i];
        if (p->p_type != PT_LOAD || !p->p_memsz || (p->p_flags & DL_W)) continue;
        size_t start = page_start(p->p_vaddr);
        int flags = PROT_READ | ((p->p_flags & DL_X) ? PROT_EXEC : 0);
        if (mprotect(m->base + start, p->p_vaddr + p->p_memsz - start, flags)) return errno;
    }
    if (layout->relro) {
        const Elf64_Phdr *r = layout->relro;
        size_t start = page_start(r->p_vaddr);
        if (mprotect(m->base + start, r->p_vaddr + r->p_memsz - start, PROT_READ)) return errno;
    }
    return 0;
}

static int load_file(struct module *m, struct layout *layout) {
    int fd = open(m->path, O_RDONLY | O_CLOEXEC);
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
    if (!error) error = map_module(m, layout, file, (size_t)st.st_size);
    free(file);
    return error;
}

static struct module *find_handle(void *handle) {
    for (unsigned i = 0; i < DL_MAX_MODULES; ++i)
        if (modules[i].handle == handle && handle) return &modules[i];
    return NULL;
}

/* Acyclic edges and one slot per path bound both load and release depth.
 * References cover direct opens plus dependencies. Only direct opens get
 * public tokens, so a provider can outlive its last application handle. */
static void release(struct module *m) {
    if (--m->references) return;
    for (unsigned i = 0; i < m->dependencies.count; ++i) release(m->dependencies.items[i]);
    free(m->path);
    /* Keep failed unmaps in unpublished slots for retry on the next load. */
    if (m->base && !munmap(m->base, m->size)) m->base = NULL;
    *m = (struct module){.base = m->base, .size = m->size};
}

static int sibling_path(const struct module *m, const char *name, char *path) {
    /* DT_NEEDED is a basename in the caller's trusted directory. Refuse
     * all separators, traversal, drive prefixes and path substitutions. */
    if (!*name || *name == '.') return ENOEXEC;
    size_t prefix = strrchr(m->path, '/') + 1 - m->path;
    size_t length = strnlen(name, PATH_MAX - prefix);
    if (length == PATH_MAX - prefix) return ENAMETOOLONG;
    for (size_t i = 0; i < length; ++i) {
        char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '+' || c == '.'))
            return ENOEXEC;
    }
    memcpy(path, m->path, prefix);
    memcpy(path + prefix, name, length + 1);
    return 0;
}

/* The caller holds module_lock. Reuse one path buffer across all levels
 * and free each input file before following dependencies. */
static int acquire(const char *name, char *scratch, struct module **result) {
    struct module *slot = NULL;
    for (unsigned i = 0; i < DL_MAX_MODULES; ++i) {
        struct module *m = &modules[i];
        if (!m->path) {
            if (m->base && munmap(m->base, m->size)) continue;
            m->base = NULL;
            slot = m;
        } else if (!strcmp(m->path, name)) {
            if (m->loading) return ELOOP;
            if (m->references == UINT_MAX) return EOVERFLOW;
            ++m->references;
            *result = m;
            return 0;
        }
    }
    if (!slot) return EMFILE;
    if (!(slot->path = strdup(name))) return ENOMEM;
    slot->references = 1;
    slot->loading = 1;
    struct layout *layout = calloc(1, sizeof(*layout));
    int error = layout ? load_file(slot, layout) : ENOMEM;
    for (unsigned i = 0; !error && i < layout->nneeded; ++i) {
        if (layout->needed[i] >= layout->tags[DL_STRSZ]) {
            error = ENOEXEC;
            break;
        }
        error = sibling_path(slot, slot->strings + layout->needed[i], scratch);
        if (error) break;
        struct module *dep;
        error = acquire(scratch, scratch, &dep);
        if (!error) {
            if (contains(&slot->dependencies, dep)) release(dep);
            else slot->dependencies.items[slot->dependencies.count++] = dep;
        }
    }
    slot->declared = slot->dependencies.count;
    if (!error) error = relocate(slot, layout);
    if (!error) error = seal_module(slot, layout);
    free(layout);
    if (error) release(slot);
    else {
        slot->loading = 0;
        *result = slot;
    }
    return error;
}

void *dlopen(const char *filename, int flags) {
    if (!filename || filename[0] != '/' ||
        (flags != RTLD_NOW && flags != (RTLD_NOW | RTLD_GLOBAL))) {
        set_dlerror(ENOSYS, "expected absolute module path and RTLD_NOW");
        return NULL;
    }
    if (strnlen(filename, PATH_MAX) == PATH_MAX) {
        set_dlerror(ENAMETOOLONG, "module path too long");
        return NULL;
    }
    char scratch[PATH_MAX];
    pthread_mutex_lock(&module_lock);
    struct module *m;
    int error = serial == UINTPTR_MAX ? EOVERFLOW : acquire(filename, scratch, &m);
    void *handle = NULL;
    if (!error) {
        /* Never dereference caller-supplied handles or recycle a token. */
        if (!m->opens++) m->handle = (void *)++serial;
        if ((flags & RTLD_GLOBAL) && !m->global_order) {
            if (m->opens > 1) ++serial;
            m->global_order = serial;
        }
        handle = m->handle;
    }
    pthread_mutex_unlock(&module_lock);
    if (error) set_dlerror(error, error == ENOEXEC ? "unsupported or unresolved shared object" :
                                  error == ELOOP ? "cyclic module dependency" :
                                                   "cannot open shared object or dependency");
    return handle;
}

void *dlsym(void *handle, const char *symbol) {
    pthread_mutex_lock(&module_lock);
    struct module *m = find_handle(handle);
    void *result = NULL;
    if ((m || handle == RTLD_DEFAULT) && symbol && *symbol) {
        struct module_list scope;
        search_scope(&scope, m);
        struct dl_symbol s;
        struct module *owner = lookup(&scope, symbol, &s);
        if (owner) result = owner->base + s.value;
    }
    pthread_mutex_unlock(&module_lock);
    if (!result) {
        if (!handle) set_dlerror(ENOENT, "global symbol not found");
        else if (!m) set_dlerror(EBADF, "invalid module handle");
        else set_dlerror(ENOENT, "module symbol not found");
    }
    return result;
}

int dlclose(void *handle) {
    pthread_mutex_lock(&module_lock);
    struct module *m = find_handle(handle);
    int error = 0;
    if (!m) error = handle ? EBADF : ENOSYS;
    else if (m->references == 1 && munmap(m->base, m->size)) error = errno;
    else {
        if (m->references == 1) m->base = NULL;
        if (!--m->opens) {
            m->handle = NULL;
            m->global_order = 0;
        }
        release(m);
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

#endif
