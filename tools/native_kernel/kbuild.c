/* Q35 kernel builder for trusted TinyCC sources and relocatable objects.
 * Statically link the subset emitted by the matched SrvrOS x86-64 compiler.
 * No user startup, libraries, dynamic loader or host linker are involved. */
#define CC "/fat/sdk/bootstrap/cc"
#define BASE 0xffffffff80000000ULL
#define SRVROS_KERNEL_LINK
#include "elf64link.h"

extern char **environ;
static size_t got;

static void load_sources(void) {
    current = "sources";
    FILE *in = fopen(current, "r");
    if (!in) die("cannot open", "");
    char line[160];
    while (fgets(line, sizeof line, in)) {
        char *end = strchr(line,'\n');
        if (!end || end == line || count == MAX_OBJECTS) die("bad manifest",line);
        *end = 0;
        struct object *o = &files[count];
        strcpy(o->source,line);
        snprintf(o->path,sizeof o->path,"obj/k%d.o",count);
        count++;
    }
    if (ferror(in) || fclose(in) || !count) die("cannot read", "");
}

static void compile(struct object *o) {
    char *args[] = {CC, "-mno-sse", "-I.", "-Ishared/include", "-Ikernel/include",
        "-Iports/upstream/uacpi/include", "-c", "-o", o->path, o->source, NULL};
    int status;
    pid_t child;
    current = o->source;
    printf("CC %s\n", current);
    fflush(stdout);
    if (posix_spawn(&child, CC, NULL, NULL, args, environ) ||
        waitpid(child,&status,0) != child || status != 0)
        die("compiler failed", o->path);
}

static Elf64_Phdr *segment(int index, unsigned flags) {
    Elf64_Phdr *p=(Elf64_Phdr *)(image+sizeof(Elf64_Ehdr))+index;
    cursor=align_up(cursor,PAGE);
    p->p_type=PT_LOAD;
    p->p_flags=flags;
    p->p_offset=cursor;
    p->p_vaddr=p->p_paddr=address(cursor);
    p->p_align=PAGE;
    return p;
}

static void finish(Elf64_Phdr *p) {
    p->p_filesz=p->p_memsz=cursor-p->p_offset;
    if (!p->p_filesz) die("empty segment","");
}

static void link_kernel(void) {
    for (int i=0;i<count;i++) read_object(&files[i]);
    image=allocate(MAX_IMAGE);
    Elf64_Ehdr *h=(Elf64_Ehdr *)image;
    memcpy(h->e_ident,"\177ELF\2\1\1",7);
    h->e_type=ET_EXEC;
    h->e_machine=EM_X86_64;
    h->e_version=EV_CURRENT;
    h->e_ehsize=sizeof *h;
    h->e_phoff=sizeof *h;
    h->e_phentsize=sizeof(Elf64_Phdr);
    h->e_phnum=4;
    cursor=PAGE;
    Elf64_Phdr *p=segment(0,PF_R|PF_W);
    layout(".limine_requests_start",8);
    layout(".limine_requests",8);
    layout(".limine_requests_end",8);
    finish(p);
    p=segment(1,PF_R|PF_X);
    layout(".text",16);
    finish(p);
    p=segment(2,PF_R);
    layout(".rodata",16);
    finish(p);
    p=segment(3,PF_R|PF_W);
    layout(".data",PAGE);
    got=align_up(cursor,8);
    size_t slots=got_slots();
    cursor=got+slots*8;
    finish(p);
    layout(".bss",PAGE);
    p->p_memsz=cursor-p->p_offset;
    for (int i=0;i<count;i++) collect(&files[i]);
    cursor=got;
    for (int i=0;i<count;i++) relocate(&files[i]);
    h->e_entry=lookup("kmain")->value;
    current="srvros.elf";
    if (!h->e_entry || cursor!=got+slots*8) die("invalid link","");
    int fd=open("srvros.tmp",O_WRONLY|O_CREAT|O_TRUNC,0644);
    if (fd<0) die("create failed","");
    for (size_t off=0;off<cursor;) {
        size_t chunk=cursor-off;
        ssize_t n=write(fd,image+off,chunk>65536 ? 65536 : chunk);
        if (n<=0) die("write failed","");
        off+=n;
    }
    if (close(fd) || rename("srvros.tmp",current)) die("publish failed","");
    printf("LD srvros.elf (%d objects, %lu bytes)\n",count,(unsigned long)cursor);
}

int main(int argc,char **argv) {
    int link_only=argc==2 && !strcmp(argv[1],"link");
    if (argc!=1 && !link_only) return 2;
    load_sources();
    if (!link_only)
        for (int i=0;i<count;i++) compile(&files[i]);
    link_kernel();
    return 0;
}
