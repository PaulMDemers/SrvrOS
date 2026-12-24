/* Runtime linking for static SrvrOS executables. Shared objects are trusted
 * x86-64 SDK code. Parse the file snapshot, never writable relocation targets.
 * No section table, compiler runtime, or application-specific ABI is required. */
#include <dlfcn.h>
#include <dirent.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <link.h>
#include <math.h>
#include <pthread.h>
#include <pwd.h>
#include <spawn.h>
#include <sys/wait.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <strings.h>
#include <poll.h>
#include <sched.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/inotify.h>
#include <sys/auxv.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <srvros/sys.h>
#include <sys/time.h>
#include <unistd.h>

enum {
    PAGE = 4096, MAX_IMAGE = 64 << 20, MAX_OBJECTS = 64,
    MAX_PHDR = 64, MAX_DEPS = 32, MAX_SYMBOLS = 1 << 18,
    ET_DYN = 3, EM_X86_64 = 62, PF_X = 1, PF_W = 2, PF_R = 4,
    PT_GNU_RELRO = 0x6474e552,
    DT_NULL = 0, DT_NEEDED = 1, DT_PLTRELSZ = 2, DT_HASH = 4,
    DT_STRTAB = 5, DT_SYMTAB = 6, DT_RELA = 7, DT_RELASZ = 8,
    DT_RELAENT = 9, DT_STRSZ = 10, DT_SYMENT = 11, DT_INIT = 12,
    DT_FINI = 13, DT_SONAME = 14, DT_RPATH = 15, DT_SYMBOLIC = 16,
    DT_REL = 17, DT_RELSZ = 18, DT_PLTREL = 20, DT_TEXTREL = 22,
    DT_JMPREL = 23, DT_INIT_ARRAY = 25, DT_FINI_ARRAY = 26,
    DT_INIT_ARRAYSZ = 27, DT_FINI_ARRAYSZ = 28, DT_RUNPATH = 29,
    DT_FLAGS = 30, DT_GNU_HASH = 0x6ffffef5, DT_RELR = 36,
    DT_VERSYM = 0x6ffffff0, DT_FLAGS_1 = 0x6ffffffb,
    STB_GLOBAL = 1, STB_WEAK = 2, STT_FUNC = 2, STT_TLS = 6, SHN_ABS = 0xfff1,
    R_NONE = 0, R_64 = 1, R_GLOB_DAT = 6, R_JUMP_SLOT = 7, R_RELATIVE = 8,
    R_DTPMOD64 = 16, R_DTPOFF64 = 17
};

typedef struct {
    uint32_t name;
    uint8_t info, other;
    uint16_t section;
    uint64_t value, size;
} Symbol;

typedef struct {
    uint64_t offset, info;
    int64_t addend;
} Rela;

typedef struct TlsBlock {
    pthread_t tid;
    void *allocation;
    unsigned char *data;
    struct TlsBlock *next;
} TlsBlock;

typedef struct Object Object;
struct Object {
    char path[PATH_MAX];
    unsigned char *file, *base;
    size_t size, phnum, nsyms, ndeps;
    Elf64_Phdr ph[MAX_PHDR];
    uint64_t tag[DT_FLAGS+1], needed[MAX_DEPS];
    Symbol *symbols;
    char *strings;
    Object *deps[MAX_DEPS];
    /* A relocated pointer can also refer to a global outside DT_NEEDED. */
    Object *providers[MAX_OBJECTS];
    size_t nproviders;
    uintptr_t handle;
    const Elf64_Phdr *tls;
    TlsBlock *blocks;
    void *dso;
    unsigned opens, pins;
    int global, symbolic, live, visiting;
};

/* Load order determines global lookup. Initialization order determines
 * teardown, including when a library was already open as a dependency. */
static Object *objects[MAX_OBJECTS], *initialized[MAX_OBJECTS];
static size_t count, ninit;
static Object *program;
static uintptr_t serial = 1; /* 0 is RTLD_DEFAULT, 1 is the main executable. */
static unsigned main_opens;
static int exit_registered;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static _Thread_local unsigned depth;
static _Thread_local int pending;
static _Thread_local char error_text[256];

static void enter(void) {
    if (!depth) pthread_mutex_lock(&lock);
    depth++;
}

static void leave(void) {
    if (!--depth) pthread_mutex_unlock(&lock);
}

static int fail(int code, const char *what, const char *detail) {
    snprintf(error_text, sizeof(error_text), "%s: %.180s", what, detail);
    pending = 1;
    errno = code;
    return 0;
}

char *dlerror(void) {
    if (!pending) return NULL;
    pending = 0;
    return error_text;
}

static int fits(uint64_t start, uint64_t size, uint64_t limit) {
    return start <= limit && size <= limit-start;
}

static size_t round_page(size_t n) {
    return (n+PAGE-1) & ~(size_t)(PAGE-1);
}

static int contains(Object *o, uint64_t addr, uint64_t len, unsigned flags) {
    for (size_t i=0; i<o->phnum; i++) {
        const Elf64_Phdr *p = &o->ph[i];
        if (p->p_type == PT_LOAD && (p->p_flags & flags) == flags &&
            addr >= p->p_vaddr && fits(addr-p->p_vaddr, len, p->p_memsz))
            return 1;
    }
    return 0;
}

/* Translate an ELF virtual address to the original file, excluding BSS. */
static const void *metadata(Object *o, uint64_t addr, size_t len, size_t align) {
    for (size_t i=0; i<o->phnum; i++) {
        const Elf64_Phdr *p = &o->ph[i];
        if (p->p_type != PT_LOAD || addr < p->p_vaddr) continue;
        uint64_t off = addr-p->p_vaddr;
        if (fits(off, len, p->p_filesz) && !((p->p_offset+off)%align))
            return o==program ? (const void *)(uintptr_t)addr : o->file+p->p_offset+off;
    }
    return NULL;
}

/* GNU hash has no nchain field. The greatest non-empty bucket starts
 * the final chain, whose low bit marks the last dynamic symbol. */
static size_t symbol_count(Object *o, uint64_t gnu) {
    if (o->tag[DT_HASH]) {
        const uint32_t *h = metadata(o, o->tag[DT_HASH], 8, 4);
        return h ? h[1] : 0;
    }
    const uint32_t *h = gnu ? metadata(o, gnu, 16, 4) : NULL;
    if (!h || !h[0] || !h[2] || h[0]>MAX_SYMBOLS || h[2]>MAX_SYMBOLS) return 0;
    uint64_t buckets = gnu+16+8*h[2];
    const uint32_t *b = metadata(o, buckets, 4*h[0], 4);
    if (!b) return 0;
    uint32_t last = 0;
    for (size_t i=0; i<h[0]; i++) if (b[i]>last) last=b[i];
    if (!last) return h[1];
    if (last<h[1]) return 0;
    for (; last<MAX_SYMBOLS; last++) {
        const uint32_t *v = metadata(o, buckets+4*h[0]+4*(last-h[1]), 4, 4);
        if (!v) break;
        if (*v & 1) return last+1;
    }
    return 0;
}

static int dynamic_table(Object *o, const Elf64_Phdr *dynamic);

static int parse(Object *o, size_t len) {
    const Elf64_Ehdr *eh = (const void *)o->file;
    if (len<sizeof(*eh) || memcmp(eh->e_ident,"\177ELF\2\1\1",7) ||
        eh->e_machine!=EM_X86_64 || eh->e_type!=ET_DYN || eh->e_version!=1 ||
        eh->e_ehsize!=sizeof(*eh) || eh->e_phentsize!=sizeof(Elf64_Phdr) ||
        eh->e_phnum>MAX_PHDR || !fits(eh->e_phoff, eh->e_phnum*sizeof(Elf64_Phdr), len))
        return fail(ENOEXEC,"Expected x86-64 ELF shared object",o->path);
    o->phnum=eh->e_phnum;
    memcpy(o->ph, o->file+eh->e_phoff, o->phnum*sizeof(Elf64_Phdr));
    const Elf64_Phdr *dynamic = NULL;
    for (size_t i=0; i<o->phnum; i++) {
        const Elf64_Phdr *p=&o->ph[i];
        if (p->p_type==PT_INTERP)
            return fail(ENOEXEC,"Unsupported interpreter",o->path);
        if (p->p_type==PT_TLS) {
            if (o->tls || p->p_filesz>p->p_memsz || p->p_memsz>MAX_IMAGE ||
                p->p_align>MAX_IMAGE || (p->p_align & (p->p_align-1))) goto invalid;
            o->tls=p;
        }
        if (p->p_type==PT_DYNAMIC) {
            if (dynamic) goto invalid;
            dynamic=p;
        }
        if (p->p_type!=PT_LOAD || (!p->p_memsz && !p->p_filesz)) continue;
        if (p->p_filesz>p->p_memsz || !fits(p->p_offset,p->p_filesz,len) ||
            !fits(p->p_vaddr,p->p_memsz,MAX_IMAGE) || p->p_vaddr<o->size ||
            ((p->p_offset ^ p->p_vaddr) & (PAGE-1)) ||
            (p->p_flags & (PF_X|PF_W))==(PF_X|PF_W)) goto invalid;
        o->size=round_page(p->p_vaddr+p->p_memsz);
    }
    if (!o->size || !dynamic) goto invalid;
    if (o->tls && o->tls->p_filesz &&
        !contains(o,o->tls->p_vaddr,o->tls->p_filesz,PF_R)) goto invalid;
    for (size_t i=0; i<o->phnum; i++) {
        const Elf64_Phdr *p=&o->ph[i];
        if (p->p_type==PT_GNU_EH_FRAME &&
            (!p->p_filesz || !contains(o,p->p_vaddr,p->p_filesz,PF_R))) goto invalid;
    }
    if (!dynamic_table(o,dynamic)) return 0;
    o->base=mmap(NULL,o->size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (o->base==MAP_FAILED) {
        o->base=NULL;
        return fail(ENOMEM,"Cannot map shared object",o->path);
    }
    for (size_t i=0; i<o->phnum; i++) {
        const Elf64_Phdr *p=&o->ph[i];
        if (p->p_type==PT_LOAD && p->p_filesz)
            memcpy(o->base+p->p_vaddr,o->file+p->p_offset,p->p_filesz);
    }
    return 1;
invalid:
    return fail(ENOEXEC,"Invalid ELF segment",o->path);
}

static int dynamic_table(Object *o, const Elf64_Phdr *dynamic) {
    if (!dynamic || dynamic->p_filesz%16) goto invalid;
    const uint64_t *table=metadata(o,dynamic->p_vaddr,dynamic->p_filesz,8);
    if (!table) goto invalid;
    uint64_t *t=o->tag, gnu=0;
    size_t n=dynamic->p_filesz/8, i;
    for (i=0; i<n; i+=2) {
        uint64_t key=table[i], value=table[i+1];
        if (key==DT_NULL) break;
        if (key==DT_NEEDED) {
            if (o->ndeps==MAX_DEPS) goto invalid;
            o->needed[o->ndeps++]=value;
        } else if (key==DT_RELR || key==DT_REL || key==DT_RELSZ ||
                   key==DT_VERSYM || key==DT_TEXTREL ||
                   (key==DT_FLAGS && (value & 4)) ||
                   (key==DT_FLAGS_1 && (value & 0x8000000)))
            return fail(ENOEXEC,"Unsupported dynamic linking feature",o->path);
        else if (key==DT_GNU_HASH) gnu=value;
        else if (key==DT_SYMBOLIC) o->symbolic=1;
        else if (key<=DT_FLAGS) t[key]=value;
    }
    if (i==n || !t[DT_STRSZ] || !t[DT_STRTAB] || !t[DT_SYMTAB] ||
        t[DT_SYMENT]!=sizeof(Symbol)) goto invalid;
    o->symbolic |= !!(t[DT_FLAGS]&2);
    o->nsyms=symbol_count(o,gnu);
    if (!o->nsyms || o->nsyms>MAX_SYMBOLS) goto invalid;
    size_t bytes=o->nsyms*sizeof(Symbol);
    const Symbol *symbols=metadata(o,t[DT_SYMTAB],bytes,8);
    const char *strings=metadata(o,t[DT_STRTAB],t[DT_STRSZ],1);
    if (!symbols || !strings || strings[0] || strings[t[DT_STRSZ]-1] ||
        t[DT_SONAME]>=t[DT_STRSZ] || t[DT_RPATH]>=t[DT_STRSZ] ||
        t[DT_RUNPATH]>=t[DT_STRSZ]) goto invalid;
    for (i=0; i<o->ndeps; i++) if (o->needed[i]>=t[DT_STRSZ]) goto invalid;
    for (i=0; i<o->nsyms; i++) {
        const Symbol *s=&symbols[i];
        unsigned type=s->info & 15;
        if (s->name>=t[DT_STRSZ] || type==10) goto invalid;
        if (type==STT_TLS) {
            if (s->section && (!o->tls || !fits(s->value,s->size,o->tls->p_memsz))) goto invalid;
            continue;
        }
        if (o!=program && s->section && s->section!=SHN_ABS &&
            !contains(o,s->value,type==STT_FUNC ? 1 : s->size,type==STT_FUNC ? PF_X : 0))
            goto invalid;
    }
    o->symbols=malloc(bytes);
    o->strings=malloc(t[DT_STRSZ]);
    if (!o->symbols || !o->strings) return fail(ENOMEM,"Out of memory",o->path);
    memcpy(o->symbols,symbols,bytes);
    memcpy(o->strings,strings,t[DT_STRSZ]);
    return 1;
invalid:
    return fail(ENOEXEC,"Invalid ELF metadata or segment",o->path);
}

/* Module IDs are never recycled. A TLS block belongs to one live SrvrOS
 * thread and one DSO. File-backed initializers may themselves be relocated. */
typedef struct {
    uintptr_t module, offset;
} TlsIndex;

static void *tls_address(Object *o, size_t offset) {
    const Elf64_Phdr *tls=o->tls;
    if (!tls || offset>=tls->p_memsz) abort();
    if (o==program) {
        /* Variant II TLS. A preempting executable symbol must refer to the
         * kernel's existing block, including in dlsym on worker threads. */
        size_t align=tls->p_align ? tls->p_align : 16;
        size_t size=(tls->p_memsz+align-1)&~(align-1);
        return (unsigned char *)__builtin_thread_pointer()-size+offset;
    }
    pthread_t tid=pthread_self();
    TlsBlock *b=o->blocks;
    while (b && !pthread_equal(b->tid,tid)) b=b->next;
    if (!b) {
        b=malloc(sizeof(*b));
        size_t align=tls->p_align<sizeof(void *) ? sizeof(void *) : tls->p_align;
        size_t bias=tls->p_vaddr%align;
        if (!b || posix_memalign(&b->allocation,align,bias+tls->p_memsz)) abort();
        b->data=(unsigned char *)b->allocation+bias;
        if (tls->p_filesz) memcpy(b->data,o->base+tls->p_vaddr,tls->p_filesz);
        memset(b->data+tls->p_filesz,0,tls->p_memsz-tls->p_filesz);
        b->tid=tid;
        b->next=o->blocks;
        o->blocks=b;
    }
    return b->data+offset;
}

void *__tls_get_addr(const TlsIndex *index) {
    enter();
    for (size_t i=0; i<count; i++) {
        if (objects[i]->handle!=index->module) continue;
        void *p=tls_address(objects[i],index->offset);
        leave();
        return p;
    }
    abort();
}

static void release_blocks(Object *o, int all) {
    TlsBlock **link=&o->blocks;
    while (*link) {
        TlsBlock *b=*link;
        if (all || pthread_equal(b->tid,pthread_self())) {
            *link=b->next;
            free(b->allocation);
            free(b);
        } else link=&b->next;
    }
}

/* After both C++ and pthread-key destructors. */
void __srvros_dl_thread_exit(void) {
    enter();
    for (size_t i=0; i<count; i++) release_blocks(objects[i],0);
    leave();
}

typedef void (*Destructor)(void *);
extern int __cxa_atexit(Destructor, void *, void *);
extern int __cxa_thread_atexit(Destructor, void *, void *);
extern void __cxa_finalize(void *);
static void collect(void);

static Object *owner_of(void *handle) {
    for (size_t i=0; i<count; i++) {
        Object *o=objects[i];
        if (o!=program && (uintptr_t)handle-(uintptr_t)o->base<o->size) return o;
    }
    return NULL;
}

static int dso_atexit(Destructor fn, void *arg, void *handle) {
    enter();
    Object *o=owner_of(handle);
    if (o) o->dso=handle;
    int result=__cxa_atexit(fn,arg,handle);
    leave();
    return result;
}

typedef struct {
    Destructor fn;
    void *arg;
    Object *owner;
} TlsDestructor;

static void finish_tls(void *raw) {
    TlsDestructor record=*(TlsDestructor *)raw;
    free(raw);
    record.fn(record.arg);
    enter();
    if (!--record.owner->pins && !record.owner->opens) collect();
    leave();
}

/* A pending destructor is a live reference, including to all its providers.
 * Invoke user code outside the loader lock, then drop the pin from libc. */
static int dso_thread_atexit(Destructor fn, void *arg, void *handle) {
    enter();
    Object *o=owner_of(handle);
    if (!o) {
        leave();
        return __cxa_thread_atexit(fn,arg,handle);
    }
    TlsDestructor *record=malloc(sizeof(*record));
    int result=-1;
    if (record) {
        *record=(TlsDestructor){fn,arg,o};
        result=__cxa_thread_atexit(finish_tls,record,handle);
        if (!result) o->pins++;
        else free(record);
    }
    leave();
    return result;
}

/* LLVM's ELF unwinder calls this on each frame. Keep the mapping stable
 * during iteration and avoid caching addresses beyond the callback. */
extern const Elf64_Ehdr __ehdr_start __attribute__((weak));
int dl_iterate_phdr(int (*callback)(struct dl_phdr_info *,size_t,void *),void *arg) {
    if (!callback) return 0;
    enter();
    int result=0;
    if (!program && &__ehdr_start) {
        const Elf64_Ehdr *eh=&__ehdr_start;
        struct dl_phdr_info info={0,"",(const void *)((const char *)eh+eh->e_phoff),eh->e_phnum};
        result=callback(&info,sizeof(info),arg);
    }
    for (size_t i=0; !result && i<count; i++) {
        Object *o=objects[i];
        struct dl_phdr_info info={(uintptr_t)o->base,o->path,o->ph,o->phnum};
        result=callback(&info,sizeof(info),arg);
    }
    leave();
    return result;
}

/* Static executables opt into exporting additional functions and data.
 * Keep one copy of libc state (notably malloc and errno) in the process. */
extern void *srvros_dl_export(const char *) __attribute__((weak));

extern void *__srvros_cxx_export(const char *) __attribute__((weak));

static void *main_symbol(const char *name) {
    void *address = srvros_dl_export ? srvros_dl_export(name) : NULL;
    if (address) return address;
    if (!strcmp(name,"__tls_get_addr")) return (void *)__tls_get_addr;
    if (!strcmp(name,"__cxa_atexit")) return (void *)dso_atexit;
    if (!strcmp(name,"__cxa_finalize")) return (void *)__cxa_finalize;
    if (!strcmp(name,"__cxa_thread_atexit") || !strcmp(name,"__cxa_thread_atexit_impl"))
        return (void *)dso_thread_atexit;
    if (__srvros_cxx_export && (address=__srvros_cxx_export(name))) return address;
#define EXPORT(fn) if (!strcmp(name,#fn)) return (void *)&fn
    EXPORT(memcpy); EXPORT(memmove); EXPORT(memset); EXPORT(memcmp); EXPORT(memchr);
    EXPORT(strcmp); EXPORT(strncmp); EXPORT(strchr); EXPORT(strrchr); EXPORT(strstr);
    EXPORT(strtol); EXPORT(strtoul); EXPORT(strtod); EXPORT(strlen); EXPORT(strdup);
    EXPORT(strcpy); EXPORT(strncpy); EXPORT(strerror); EXPORT(__errno_location);
    EXPORT(malloc); EXPORT(calloc); EXPORT(realloc); EXPORT(free); EXPORT(abort);
    EXPORT(gettimeofday); EXPORT(snprintf); EXPORT(printf); EXPORT(puts);
    EXPORT(open); EXPORT(openat); EXPORT(close); EXPORT(read); EXPORT(write);
    EXPORT(fcntl); EXPORT(readv); EXPORT(pread); EXPORT(pwrite); EXPORT(fsync);
    EXPORT(pread64); EXPORT(pwrite64); EXPORT(isatty); EXPORT(ioctl);
    EXPORT(epoll_create1); EXPORT(epoll_ctl); EXPORT(epoll_wait); EXPORT(eventfd);
    EXPORT(getauxval); EXPORT(pause);
    EXPORT(getuid); EXPORT(getpwuid_r); EXPORT(exit);
    EXPORT(pipe2); EXPORT(kill); EXPORT(waitpid);
    EXPORT(posix_spawn); EXPORT(posix_spawnp);
    EXPORT(posix_spawn_file_actions_init); EXPORT(posix_spawn_file_actions_destroy);
    EXPORT(posix_spawn_file_actions_adddup2); EXPORT(posix_spawn_file_actions_addclose);
    EXPORT(pow); EXPORT(log10); EXPORT(powf); EXPORT(logf); EXPORT(expf);
    EXPORT(sinf); EXPORT(cosf); EXPORT(sincosf); EXPORT(tanf); EXPORT(hypotf);
    EXPORT(asinf); EXPORT(acosf); EXPORT(atanf); EXPORT(atan2f);
    EXPORT(lstat); EXPORT(fstatat); EXPORT(mkdir); EXPORT(mkdirat);
    EXPORT(unlink); EXPORT(unlinkat); EXPORT(rmdir); EXPORT(rename);
    EXPORT(opendir); EXPORT(fdopendir); EXPORT(readdir); EXPORT(dirfd);
    EXPORT(telldir); EXPORT(closedir);
    EXPORT(writev); EXPORT(poll); EXPORT(stat); EXPORT(fstat); EXPORT(lseek);
    EXPORT(getcwd); EXPORT(getenv); EXPORT(sysconf); EXPORT(syscall); EXPORT(getrandom);
    EXPORT(clock_nanosleep); EXPORT(nanosleep); EXPORT(getpid); EXPORT(sched_getaffinity);
    EXPORT(clock_gettime); EXPORT(sched_yield); EXPORT(strerror_r); EXPORT(bcmp);
    EXPORT(posix_memalign); EXPORT(mmap); EXPORT(mprotect); EXPORT(munmap);
    EXPORT(pthread_self); EXPORT(pthread_getattr_np); EXPORT(pthread_attr_getstack);
    EXPORT(pthread_attr_init); EXPORT(pthread_attr_destroy);
    EXPORT(pthread_attr_getguardsize); EXPORT(pthread_attr_setstacksize);
    EXPORT(pthread_create); EXPORT(pthread_join); EXPORT(pthread_detach);
    EXPORT(pthread_setname_np); EXPORT(pthread_getname_np);
    EXPORT(pthread_key_create); EXPORT(pthread_key_delete); EXPORT(pthread_setspecific);
    EXPORT(pthread_getspecific); EXPORT(dl_iterate_phdr);
    EXPORT(link); EXPORT(linkat); EXPORT(symlink); EXPORT(symlinkat);
    EXPORT(readlink); EXPORT(readlinkat); EXPORT(realpath);
    EXPORT(inotify_init); EXPORT(inotify_init1); EXPORT(inotify_add_watch); EXPORT(inotify_rm_watch);
    EXPORT(dlopen); EXPORT(dlsym); EXPORT(dlclose); EXPORT(dlerror); EXPORT(dladdr);
#undef EXPORT
    return NULL;
}

static int visible(const Symbol *s) {
    unsigned binding=s->info>>4, visibility=s->other&3;
    return s->section && (binding==STB_GLOBAL || binding==STB_WEAK) &&
        (visibility==0 || visibility==3);
}

static uintptr_t address(Object *o, const Symbol *s) {
    return s->section==SHN_ABS ? s->value : (uintptr_t)o->base+s->value;
}

static const Symbol *find(Object *o, const char *name) {
    for (size_t i=1; i<o->nsyms; i++) {
        const Symbol *s=&o->symbols[i];
        if (visible(s) && !strcmp(o->strings+s->name,name)) return s;
    }
    return NULL;
}

typedef struct {
    Object *list[MAX_OBJECTS];
    size_t n;
} Scope;

static void append(Object **list, size_t *n, Object *o) {
    for (size_t i=0; i<*n; i++) if (list[i]==o) return;
    list[(*n)++]=o; /* There are at most MAX_OBJECTS distinct objects. */
}

static Scope scope_for(Object *root) {
    Scope scope={0};
    if (!root) {
        for (size_t i=0; i<count; i++)
            if (objects[i]->global) append(scope.list,&scope.n,objects[i]);
    } else {
        append(scope.list,&scope.n,root);
        for (size_t i=0; i<scope.n; i++) {
            Object *o=scope.list[i];
            for (size_t j=0; j<o->ndeps; j++) append(scope.list,&scope.n,o->deps[j]);
        }
    }
    return scope;
}

static int lookup(const Scope *scope, const char *name, Object *consumer, uintptr_t *out) {
    for (size_t i=0; i<scope->n; i++) {
        Object *o=scope->list[i];
        const Symbol *s=find(o,name);
        if (!s) continue;
        if ((s->info&15)==STT_TLS) {
            if (consumer) return 0;
            *out=(uintptr_t)tls_address(o,s->value);
            return 1;
        }
        *out=address(o,s);
        if (consumer && consumer!=o) append(consumer->providers,&consumer->nproviders,o);
        return 1;
    }
    return 0;
}

static int resolve(Object *o, const Symbol *s, const Scope *scope, uintptr_t *out) {
    if ((s->info&15)==STT_TLS) return fail(ENOEXEC,"Expected dynamic TLS relocation",o->path);
    if (s->section && (o->symbolic || !visible(s) || (s->other&3)==3)) {
        *out=address(o,s);
        return 1;
    }
    const char *name=o->strings+s->name;
    *out=(uintptr_t)main_symbol(name);
    if (*out || lookup(scope,name,o,out)) return 1;
    if ((s->info>>4)==STB_WEAK) return 1;
    return fail(ENOEXEC,"Undefined symbol",name);
}

/* x86-64 general-dynamic references use a module/offset pair. Local
 * dynamic code uses a module-only relocation and adds the offset itself. */
static int tls_relocation(Object *o, const Scope *scope, const Rela *r, uintptr_t *out) {
    size_t index=r->info>>32;
    Object *provider=o;
    const Symbol *sym=&o->symbols[index];
    if (index && (!sym->section || (!o->symbolic && visible(sym) && !(sym->other&3)))) {
        provider=NULL;
        const char *name=o->strings+sym->name;
        for (size_t i=0; i<scope->n; i++) {
            const Symbol *candidate=find(scope->list[i],name);
            if (candidate && (candidate->info&15)==STT_TLS) {
                provider=scope->list[i];
                sym=candidate;
                break;
            }
        }
        if (!provider) return fail(ENOEXEC,"Undefined TLS symbol",name);
    }
    if (!provider->tls || (index && (sym->info&15)!=STT_TLS))
        return fail(ENOEXEC,"Missing TLS template",o->path);
    if (provider!=o) append(o->providers,&o->nproviders,provider);
    if ((uint32_t)r->info==R_DTPMOD64) *out=provider->handle;
    else *out=(index ? sym->value : 0)+r->addend;
    return 1;
}

static int relocate(Object *o, const Scope *scope, uint64_t addr, size_t size) {
    if (!size) return 1;
    const Rela *r=metadata(o,addr,size,8);
    if (!addr || !r || size%sizeof(*r)) return fail(ENOEXEC,"Invalid RELA table",o->path);
    for (size_t j=0; j<size/sizeof(*r); j++,r++) {
        uint32_t type=(uint32_t)r->info;
        size_t index=r->info>>32;
        if (type==R_NONE) continue;
        if (index>=o->nsyms || !contains(o,r->offset,8,PF_W))
            return fail(ENOEXEC,"Invalid relocation target",o->path);
        uintptr_t value=0;
        if (type==R_RELATIVE) {
            if (index || (uint64_t)r->addend>o->size)
                return fail(ENOEXEC,"Invalid relative relocation",o->path);
            value=(uintptr_t)o->base+r->addend;
        } else if (type==R_DTPMOD64 || type==R_DTPOFF64) {
            if (!tls_relocation(o,scope,r,&value)) return 0;
        } else if (type==R_64 || type==R_GLOB_DAT || type==R_JUMP_SLOT) {
            if (index && !resolve(o,&o->symbols[index],scope,&value)) return 0;
            if (type==R_64) value+=r->addend;
        } else return fail(ENOEXEC,"Unsupported x86-64 relocation",o->path);
        memcpy((void *)((uintptr_t)o->base+r->offset),&value,sizeof(value));
    }
    return 1;
}

/* Both binding modes resolve eagerly. Never map a writable executable page. */
static int seal(Object *o, const Scope *scope) {
    uint64_t *t=o->tag;
    if ((t[DT_RELASZ] && t[DT_RELAENT]!=sizeof(Rela)) ||
        (t[DT_PLTRELSZ] && t[DT_PLTREL]!=DT_RELA))
        return fail(ENOEXEC,"Expected RELA relocations",o->path);
    if (!relocate(o,scope,t[DT_RELA],t[DT_RELASZ]) ||
        !relocate(o,scope,t[DT_JMPREL],t[DT_PLTRELSZ])) return 0;
    if (o==program) return 1; /* Kernel supplied the main segment protections. */
    free(o->file);
    o->file=NULL;
    if (mprotect(o->base,o->size,PROT_NONE)) goto protection;
    for (size_t i=0; i<o->phnum; i++) {
        const Elf64_Phdr *p=&o->ph[i];
        if (p->p_type!=PT_LOAD || !p->p_memsz) continue;
        size_t start=p->p_vaddr & ~(size_t)(PAGE-1);
        int flags=(p->p_flags&PF_R ? PROT_READ : 0) |
                  (p->p_flags&PF_W ? PROT_WRITE : 0) |
                  (p->p_flags&PF_X ? PROT_EXEC : 0);
        if (mprotect(o->base+start,round_page(p->p_vaddr+p->p_memsz)-start,flags))
            goto protection;
    }
    for (size_t i=0; i<o->phnum; i++) {
        const Elf64_Phdr *p=&o->ph[i];
        if (p->p_type!=PT_GNU_RELRO || !p->p_memsz) continue;
        if (!fits(p->p_vaddr,p->p_memsz,o->size)) goto protection;
        size_t start=p->p_vaddr & ~(size_t)(PAGE-1);
        size_t end=(p->p_vaddr+p->p_memsz) & ~(size_t)(PAGE-1);
        if (end>start && mprotect(o->base+start,end-start,PROT_READ)) goto protection;
    }
    if ((t[DT_INIT] && !contains(o,t[DT_INIT],1,PF_X)) ||
        (t[DT_FINI] && !contains(o,t[DT_FINI],1,PF_X))) goto invalid;
    for (int k=0; k<=1; k++) {
        size_t offset=t[DT_INIT_ARRAY+k], len=t[DT_INIT_ARRAYSZ+k];
        if (!len) continue;
        if (!offset || offset%8 || len%8 || !contains(o,offset,len,PF_R)) goto invalid;
        const uintptr_t *entries=(const void *)(o->base+offset);
        for (size_t j=0; j<len/8; j++)
            if (!contains(o,entries[j]-(uintptr_t)o->base,1,PF_X)) goto invalid;
    }
    return 1;
invalid:
    return fail(ENOEXEC,"Invalid init/fini entry",o->path);
protection:
    return fail(ENOEXEC,"Cannot protect shared object",o->path);
}

typedef void (*Hook)(void);

static void initialize(Object *o) {
    if (o->visiting) return;
    o->visiting=1;
    for (size_t i=0; i<o->ndeps; i++) initialize(o->deps[i]);
    if (o==program) return; /* crt0 owns the executable's init and fini arrays. */
    if (o->tag[DT_INIT]) ((Hook)(o->base+o->tag[DT_INIT]))();
    Hook *entries=o->tag[DT_INIT_ARRAYSZ] ? (void *)(o->base+o->tag[DT_INIT_ARRAY]) : NULL;
    for (size_t i=0; i<o->tag[DT_INIT_ARRAYSZ]/8; i++) entries[i]();
    initialized[ninit++]=o;
}

static void finalize(Object *o) {
    if (o->dso) __cxa_finalize(o->dso);
    Hook *entries=o->tag[DT_FINI_ARRAYSZ] ? (void *)(o->base+o->tag[DT_FINI_ARRAY]) : NULL;
    for (size_t i=o->tag[DT_FINI_ARRAYSZ]/8; i; i--) entries[i-1]();
    if (o->tag[DT_FINI]) ((Hook)(o->base+o->tag[DT_FINI]))();
}

static void destroy(Object *o) {
    release_blocks(o,1);
    if (o->base) munmap(o->base,o->size);
    free(o->file);
    free(o->symbols);
    free(o->strings);
    free(o);
}

static void mark(Object *o) {
    if (o->live) return;
    o->live=1;
    for (size_t i=0; i<o->ndeps; i++) mark(o->deps[i]);
    for (size_t i=0; i<o->nproviders; i++) mark(o->providers[i]);
}

static void collect(void) {
    for (size_t i=0; i<count; i++) objects[i]->live=0;
    for (size_t i=0; i<count; i++) if (objects[i]->opens || objects[i]->pins) mark(objects[i]);
    for (size_t i=ninit; i; i--) if (!initialized[i-1]->live) finalize(initialized[i-1]);
    size_t n=0;
    for (size_t i=0; i<ninit; i++)
        if (initialized[i]->live) initialized[n++]=initialized[i];
    ninit=n;
    n=0;
    for (size_t i=0; i<count; i++) {
        if (objects[i]->live) objects[n++]=objects[i];
        else destroy(objects[i]);
    }
    count=n;
}

static void at_exit(void) {
    enter();
    while (ninit) finalize(initialized[--ninit]);
    leave();
}

static int candidate(char *path, const char *dir, size_t len, const char *name) {
    char full[PATH_MAX];
    size_t n=strlen(name);
    if (len+n+2>sizeof(full)) return 0;
    memcpy(full,dir,len);
    full[len]='/';
    memcpy(full+len+1,name,n+1);
    return realpath(full,path)!=NULL;
}

static int locate(Object *parent, const char *name, char *path) {
    if (!*name) return 0;
    if (strchr(name,'/')) return realpath(name,path)!=NULL;
    if (parent) {
        size_t origin=strrchr(parent->path,'/')-parent->path;
        uint64_t run=parent->tag[DT_RUNPATH];
        if (!run) run=parent->tag[DT_RPATH];
        const char *p=parent->strings+run;
        while (*p) {
            const char *end=strchr(p,':');
            size_t len=end ? (size_t)(end-p) : strlen(p);
            if (len && *p=='/' && candidate(path,p,len,name)) return 1;
            if (len>=7 && !memcmp(p,"$ORIGIN",7) && (len==7 || p[7]=='/')) {
                char dir[PATH_MAX];
                if (origin+len-7<sizeof(dir)) {
                    memcpy(dir,parent->path,origin);
                    memcpy(dir+origin,p+7,len-7);
                    if (candidate(path,dir,origin+len-7,name)) return 1;
                }
            }
            if (!end) break;
            p=end+1;
        }
        if (!run && candidate(path,parent->path,origin,name)) return 1;
    }
    return candidate(path,"/fat/lib",8,name) || candidate(path,"/lib",4,name);
}

static Object *map_object(Object *parent, const char *name) {
    if (!strchr(name,'/')) {
        for (size_t i=0; i<count; i++) {
            Object *o=objects[i];
            if (o->tag[DT_SONAME] && !strcmp(o->strings+o->tag[DT_SONAME],name)) return o;
        }
    }
    char path[PATH_MAX];
    if (!locate(parent,name,path)) {
        fail(ENOENT,"Shared object not found",name);
        return NULL;
    }
    for (size_t i=0; i<count; i++) if (!strcmp(objects[i]->path,path)) return objects[i];
    if (count==MAX_OBJECTS || serial==UINTPTR_MAX) {
        fail(ENFILE,"Shared object limit",name);
        return NULL;
    }
    Object *o=calloc(1,sizeof(*o));
    if (!o) {
        fail(ENOMEM,"Out of memory",path);
        return NULL;
    }
    strcpy(o->path,path);
    objects[count++]=o;
    o->handle=++serial;
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if (fd<0) {
        fail(errno,"Cannot open shared object",path);
        return NULL;
    }
    struct stat st;
    if (fstat(fd,&st) || !S_ISREG(st.st_mode) || st.st_size<=0 || st.st_size>MAX_IMAGE) {
        close(fd);
        fail(ENOEXEC,"Invalid shared object size or type",path);
        return NULL;
    }
    size_t len=st.st_size, done=0;
    o->file=malloc(len);
    if (!o->file) {
        close(fd);
        fail(ENOMEM,"Out of memory",path);
        return NULL;
    }
    while (done<len) {
        ssize_t n=read(fd,o->file+done,len-done);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) break;
        done+=n;
    }
    close(fd);
    if (done!=len) {
        fail(EIO,"Short shared object read",path);
        return NULL;
    }
    return parse(o,len) ? o : NULL;
}

/* Traverse DT_NEEDED breadth first. Only publish a group after every
 * relocation, protection and init/fini table in that group has passed. */
static void *load(const char *name, int flags) {
    size_t before=name ? count : 0;
    Object *root=name ? map_object(NULL,name) : program;
    if (!root) goto rollback;
    for (size_t i=before; i<count; i++) {
        Object *o=objects[i];
        for (size_t j=0; j<o->ndeps; j++) {
            o->deps[j]=map_object(o,o->strings+o->needed[j]);
            if (!o->deps[j]) goto rollback;
        }
    }
    Scope group=scope_for(root), scope=scope_for(NULL);
    for (size_t i=0; i<group.n; i++) append(scope.list,&scope.n,group.list[i]);
    for (size_t i=before; i<count; i++) if (!seal(objects[i],&scope)) goto rollback;
    if (root->opens==UINT32_MAX || (!exit_registered && atexit(at_exit))) {
        fail(EOVERFLOW,"Cannot register shared object",root->path);
        goto rollback;
    }
    exit_registered=1;
    root->opens++;
    if (flags&RTLD_GLOBAL)
        for (size_t i=0; i<group.n; i++) group.list[i]->global=1;
    initialize(root);
    return (void *)root->handle;
rollback:
    while (count>before) destroy(objects[--count]);
    return NULL;
}

/* Invoked only by crt-dl.o. The SDK script maps FILEHDR and PHDRS at
 * the first load address. Executable relocations use absolute addresses.
 * Treat it as a permanent global root, and bind the entire startup graph
 * before calling any library or application constructor. */
void __srvros_dl_start(const Elf64_Ehdr *eh) {
    enter();
    program=calloc(1,sizeof(Object));
    if (!program || eh->e_phnum>MAX_PHDR || eh->e_phentsize!=sizeof(Elf64_Phdr) ||
        !fits(eh->e_phoff,eh->e_phnum*sizeof(Elf64_Phdr),PAGE) ||
        srv_exepath(program->path,sizeof(program->path))<0) goto failed;
    program->phnum=eh->e_phnum;
    memcpy(program->ph,(const char *)eh+eh->e_phoff,program->phnum*sizeof(Elf64_Phdr));
    const Elf64_Phdr *dynamic=NULL;
    for (size_t i=0; i<program->phnum; i++) {
        Elf64_Phdr *p=&program->ph[i];
        if (p->p_type==PT_DYNAMIC) dynamic=p;
        if (p->p_type==PT_TLS) program->tls=p;
    }
    if (!dynamic_table(program,dynamic)) goto failed;
    program->handle=1;
    objects[count++]=program;
    if (!load(NULL,RTLD_NOW|RTLD_GLOBAL)) goto failed;
    leave();
    return;
failed:
    fprintf(stderr,"srvros: dynamic startup failed: %s\n",pending ? error_text : "invalid program");
    _exit(127);
}

void *dlopen(const char *filename, int flags) {
    int mode=flags&~RTLD_GLOBAL;
    if (mode!=RTLD_LAZY && mode!=RTLD_NOW) {
        fail(EINVAL,"Invalid dlopen flags",filename ? filename : "main");
        return NULL;
    }
    if (depth) {
        fail(EBUSY,"Recursive dlopen",filename ? filename : "main");
        return NULL;
    }
    enter();
    void *handle;
    if (filename) handle=load(filename,flags);
    else {
        main_opens++;
        handle=(void *)1;
    }
    leave();
    return handle;
}

static Object *opened(void *handle) {
    for (size_t i=0; i<count; i++)
        if (objects[i]!=program && objects[i]->handle==(uintptr_t)handle && objects[i]->opens) return objects[i];
    return NULL;
}

void *dlsym(void *handle, const char *symbol) {
    enter();
    Object *o=opened(handle);
    uintptr_t value=0;
    if (!symbol || !*symbol) fail(EINVAL,"Invalid symbol","empty");
    else if (!o && handle!=RTLD_DEFAULT && !(handle==(void *)1 && main_opens))
        fail(EINVAL,"Invalid shared object handle",symbol);
    else {
        Scope scope=scope_for(o);
        if (!o) value=(uintptr_t)main_symbol(symbol);
        if (!value && !lookup(&scope,symbol,NULL,&value))
            fail(ENOENT,"Undefined symbol",symbol);
    }
    leave();
    return (void *)value;
}

int dlclose(void *handle) {
    if (depth) {
        fail(EBUSY,"Recursive dlclose","loader busy");
        return -1;
    }
    enter();
    int result=0;
    Object *o=opened(handle);
    if (o) {
        o->opens--;
        collect();
    } else if (handle==(void *)1 && main_opens) main_opens--;
    else {
        fail(EINVAL,"Invalid shared object handle","dlclose");
        result=-1;
    }
    leave();
    return result;
}

int dladdr(const void *addr, Dl_info *info) {
    if (!addr || !info) return 0;
    enter();
    int found=0;
    for (size_t i=0; i<count; i++) {
        Object *o=objects[i];
        uintptr_t off=(uintptr_t)addr-(uintptr_t)o->base;
        if (!contains(o,off,1,0)) continue;
        *info=(Dl_info){.dli_fname=o->path,.dli_fbase=o->base};
        for (size_t j=1; j<o->nsyms; j++) {
            Symbol *s=&o->symbols[j];
            if (!visible(s) || (s->info&15)==STT_TLS || s->section==SHN_ABS || off<s->value ||
                off-s->value >= (s->size ? s->size : 1)) continue;
            info->dli_sname=o->strings+s->name;
            info->dli_saddr=o->base+s->value;
            break;
        }
        found=1;
        break;
    }
    leave();
    return found;
}
