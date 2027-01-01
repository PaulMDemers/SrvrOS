/* Matched ELF64 relocatable inputs for the native kernel and EFI linkers.
 * The caller defines BASE (address at file offset PAGE) and can collect
 * absolute relocation sites for an image relocated by firmware. */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <spawn.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include "kelf.h"

#define PAGE 4096
#define MAX_OBJECTS 384
#define MAX_IMAGE (16 * 1024 * 1024)
#define NSYM 32768

struct object {
    char source[160], path[64];
    unsigned char *bytes;
    size_t length;
    Elf64_Ehdr *header;
    Elf64_Shdr *sections;
    Elf64_Sym *symbols;
    size_t nsym;
    Elf64_Shdr *strings, *names;
};
static struct object files[MAX_OBJECTS];
static int count;
static const char *current;
static unsigned char *image;
static size_t cursor;
static struct definition {
    const char *name;
    uint64_t value;
    int weak;
} symbols[NSYM];

static void die(const char *why, const char *detail) {
    fprintf(stderr, "link: %s: %s %s\n", current, why, detail);
    exit(1);
}

static void *allocate(size_t len) {
    void *p = mmap(NULL,len,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    if (p == MAP_FAILED) die("mapping failed", "");
    return p;
}

static void *range(struct object *o, size_t offset, size_t size) {
    if (offset > o->length || size > o->length-offset) die("truncated",o->path);
    return o->bytes + offset;
}

static Elf64_Shdr *section(struct object *o, size_t n) {
    if (n >= o->header->e_shnum) die("bad section", o->path);
    return &o->sections[n];
}

static char *string_at(struct object *o, Elf64_Shdr *table, size_t offset) {
    if (offset >= table->sh_size) die("bad string offset", o->path);
    char *s = range(o,table->sh_offset,table->sh_size);
    if (s[table->sh_size-1]) die("unterminated string table", o->path);
    return s+offset;
}

static void read_object(struct object *o) {
    current = o->source;
    int fd = open(o->path,O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd,&st) || st.st_size <= 0 || st.st_size > MAX_IMAGE)
        die("cannot read",o->path);
    o->length = st.st_size;
    o->bytes = allocate(o->length);
    for (size_t i=0; i<o->length;) {
        size_t chunk=o->length-i;
        ssize_t n=read(fd,o->bytes+i,chunk>65536 ? 65536 : chunk);
        if (n <= 0) die("read failed",o->path);
        i+=n;
    }
    close(fd);
    Elf64_Ehdr *h = o->header = range(o,0,sizeof *h);
    if (memcmp(h->e_ident,"\177ELF\2\1",6) || h->e_type!=ET_REL || h->e_machine!=EM_X86_64 ||
        h->e_shentsize!=sizeof(Elf64_Shdr)) die("expected x86-64 object",o->path);
    o->sections=range(o,h->e_shoff,h->e_shnum*sizeof(Elf64_Shdr));
    o->names=section(o,h->e_shstrndx);
    for (int i=1;i<h->e_shnum;i++) {
        Elf64_Shdr *s=section(o,i);
        s->sh_addr=0;
        if (s->sh_type==SHT_SYMTAB) {
            o->symbols=range(o,s->sh_offset,s->sh_size);
            o->nsym=s->sh_size/sizeof(Elf64_Sym);
            o->strings=section(o,s->sh_link);
        }
    }
    if (!o->symbols) die("no symbols",o->path);
}

static size_t align_up(size_t n, size_t a) {
    if (!a || a>PAGE || (a&(a-1))) die("unsupported alignment","");
    return (n+a-1)&~(a-1);
}

/* File offset PAGE is the first byte mapped at BASE. Keep each object's
 * data and BSS page-aligned since TinyCC can understate their alignment. */
static uint64_t address(size_t off) { return BASE + (off-PAGE); }

static void layout(const char *name, size_t minimum) {
    for (int i=0;i<count;i++) {
        struct object *o=&files[i];
        current=o->source;
        for (int j=1;j<o->header->e_shnum;j++) {
            Elf64_Shdr *s=section(o,j);
            /* GCC splits section families by function, string width and
             * relocation requirements (e.g. .data.rel.ro.local). */
            const char *label=string_at(o,o->names,s->sh_name);
            size_t len=strlen(name);
            if (strncmp(label,name,len) || (label[len] && label[len]!='.')) continue;
            if (!s->sh_size) { s->sh_addr=address(cursor); continue; }
            cursor=align_up(cursor,s->sh_addralign>minimum ? s->sh_addralign : minimum);
            s->sh_addr=address(cursor);
            if (s->sh_type!=SHT_NOBITS) {
                if (cursor>MAX_IMAGE || s->sh_size>MAX_IMAGE-cursor) die("image too large",name);
                memcpy(image+cursor,range(o,s->sh_offset,s->sh_size),s->sh_size);
            } else if (s->sh_size > 128*1024*1024) die("BSS too large",name);
            cursor+=s->sh_size;
        }
    }
}

static struct definition *lookup(const char *name) {
    unsigned h=0;
    for (const char *p=name;*p;p++) h=h*33+(unsigned char)*p;
    for (int i=0;i<NSYM;i++) {
        struct definition *def=&symbols[(h+i)%NSYM];
        if (!def->name || !strcmp(name,def->name)) return def;
    }
    die("symbol table full",name);
    return NULL;
}

static void collect(struct object *o) {
    current=o->source;
    for (int j=1;j<o->header->e_shnum;j++) {
        Elf64_Shdr *s=section(o,j);
        if ((s->sh_flags&SHF_ALLOC) && s->sh_size && !s->sh_addr)
            die("unmapped section",string_at(o,o->names,s->sh_name));
    }
    for (size_t i=1;i<o->nsym;i++) {
        Elf64_Sym *sym=&o->symbols[i];
        if (sym->st_shndx==SHN_UNDEF) continue;
        if (sym->st_shndx!=SHN_ABS)
            sym->st_value+=section(o,sym->st_shndx)->sh_addr;
        if (ELF64_ST_BIND(sym->st_info)==STB_LOCAL) continue;
        char *name=string_at(o,o->strings,sym->st_name);
        struct definition *def=lookup(name);
        int weak=ELF64_ST_BIND(sym->st_info)==STB_WEAK;
        if (def->name && weak) continue;
        if (def->name && !def->weak) die("duplicate",name);
        def->name=name;
        def->value=sym->st_value;
        def->weak=weak;
    }
}

static uint64_t resolve(struct object *o, size_t n) {
    if (n>=o->nsym) die("bad symbol index",o->path);
    Elf64_Sym *sym=&o->symbols[n];
    if (sym->st_shndx!=SHN_UNDEF) return sym->st_value;
    const char *name=string_at(o,o->strings,sym->st_name);
#ifdef SRVROS_KERNEL_LINK
    /* Equivalent to the normal kernel's --wrap=uacpi_notify_all. */
    if (!strcmp(name,"__real_uacpi_notify_all")) name="uacpi_notify_all";
    else if (!strcmp(name,"uacpi_notify_all")) name="__wrap_uacpi_notify_all";
#endif
    struct definition *def=lookup(name);
    if (!def->name && ELF64_ST_BIND(sym->st_info)!=STB_WEAK) die("undefined",name);
    return def->value;
}

static void relocate(struct object *o) {
    current=o->source;
    for (int i=1;i<o->header->e_shnum;i++) {
        Elf64_Shdr *s=section(o,i);
        if (s->sh_type==SHT_REL) die("expected RELA",o->path);
        if (s->sh_type!=SHT_RELA) continue;
        Elf64_Shdr *dest=section(o,s->sh_info);
        if (!dest->sh_addr || dest->sh_type==SHT_NOBITS || s->sh_size%sizeof(Elf64_Rela))
            die("bad relocation section",o->path);
        Elf64_Rela *rel=range(o,s->sh_offset,s->sh_size);
        for (size_t j=0;j<s->sh_size/sizeof *rel;j++) {
            Elf64_Rela *r=&rel[j];
            int type=ELF64_R_TYPE(r->r_info);
            size_t width=type==R_X86_64_64 ? 8 : 4;
            if (dest->sh_size<width || r->r_offset>dest->sh_size-width)
                die("relocation outside section",o->path);
            uint64_t value=resolve(o,ELF64_R_SYM(r->r_info));
            uint64_t place=dest->sh_addr+r->r_offset;
            if (type==R_X86_64_GOTPCREL) {
                if (cursor>MAX_IMAGE-8) die("GOT overflow","");
#ifdef ABSOLUTE_SITE
                ABSOLUTE_SITE(cursor);
#endif
                memcpy(image+cursor,&value,8);
                value=address(cursor);
                cursor+=8;
            } else if (type!=R_X86_64_64 && type!=R_X86_64_PC32 && type!=R_X86_64_PLT32)
                die("unsupported relocation",o->path);
            value+=r->r_addend;
            if (width==4) {
                value-=place;
                if ((int64_t)value!=(int32_t)value) die("PC-relative overflow",o->path);
            }
#ifdef ABSOLUTE_SITE
            if (width == 8) ABSOLUTE_SITE(place-BASE+PAGE);
#endif
            memcpy(image+(place-BASE)+PAGE,&value,width);
        }
    }
}

static size_t got_slots(void) {
    size_t slots=0;
    for (int i=0;i<count;i++) {
        struct object *o=&files[i];
        for (int j=1;j<o->header->e_shnum;j++) {
            Elf64_Shdr *s=section(o,j);
            if (s->sh_type!=SHT_RELA) continue;
            Elf64_Rela *r=range(o,s->sh_offset,s->sh_size);
            for (size_t n=0;n<s->sh_size/sizeof *r;n++)
                if (ELF64_R_TYPE(r[n].r_info)==R_X86_64_GOTPCREL) slots++;
        }
    }
    return slots;
}
