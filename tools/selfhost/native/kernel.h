/* Port the simple vector macros in isr.S to TinyCC's assembler. */
static void expand_isr(void)
{
    struct macro { char *name,*body,*first,*second; } macros[3];
    int count=0;
    struct list result={0};
    char *s=buf;
    while (*s) {
        char *end=strchr(s,'\n');
        if (!end) fail("unterminated ISR line",s);
        *end=0;
        if (starts(s,".macro ")) {
            if (count==3) fail("unexpected macro",s);
            struct macro *m=&macros[count++];
            char *state=NULL;
            m->name=strtok_r(s+7," ",&state);
            m->first=strtok_r(NULL," ",&state);
            m->second=strtok_r(NULL," ",&state);
            m->body=end+1;
            end=strstr(m->body,"\n.endm\n");
            if (!end || !m->first) fail("bad ISR macro",m->name);
            end++;
            *end=0;
            s=end+6;
            add(&result,"\n");
            continue;
        }
        int i;
        for (i=0;i<count;i++) {
            struct macro *m=&macros[i];
            if (!starts(s,m->name) || s[strlen(m->name)]!=' ') continue;
            char *state=NULL;
            char *first=strtok_r(s+strlen(m->name)," ,",&state);
            char *second=strtok_r(NULL," ,",&state);
            if (!first || (!!m->second)!=(!!second)) fail("macro arguments",s);
            char *body=m->body,*p;
            while ((p=strchr(body,'\\'))) {
                *p=0;
                add(&result,"%s",body);
                *p++='\\';
                if (starts(p,m->first)) {
                    add(&result,"%s",first);
                    body=p+strlen(m->first);
                } else if (second && starts(p,m->second)) {
                    add(&result,"%s",second);
                    body=p+strlen(m->second);
                } else fail("macro parameter",p);
            }
            add(&result,"%s",body);
            break;
        }
        add(&result,"%s\n",i==count?s:"");
        s=end+1;
    }
    strcpy(buf,result.data);
    while (strstr(buf,"iretq")) replace("iretq",".byte 0x48,0xcf");
}

static void kernel_file(const char *path)
{
    char *dst=fmt("kernel/%s",path);
    if (system_gcc || ends(path,".h") || ends(path,".inc")) copy(path,dst);
    else if (ends(path,".c") || ends(path,".S")) {
        readall(source(path),buf,FILE_LIMIT);
        if (ends(path,"/isr.S")) expand_isr();
        prefix(dst,ends(path,".S")?"#define __ASSEMBLER__ 1\n":"#include \"kcompat.h\"\n");
    }
}

static void kernel_visit(const char *p)
{
    if (ends(p,".inc") || ends(p,".h")) kernel_file(p);
    if (!starts(p,"kernel/src/") && !starts(p,UP "uacpi/source/")) return;
    if (!system_gcc) {
        WORDS(skip,"s3_wake.S s3_fixture.c intel_bdw_blitter.c intel_bdw_blitter_image.c intel_bdw_command_traffic.c")
            if (!strcmp(leaf(p),skip)) return;
    }
    if (ends(p,".c") || ends(p,".S")) kernel_file(p);
}

/* Collect the compilation units in deterministic order, including on exFAT. */
static int units(char **items, int limit, const char *prefix, const char *suffix)
{
    int n=0;
    for (int i=0;i<total;i++) {
        char *p=names[i];
        if (starts(p,prefix) && ends(p,suffix)) {
            if (n>=limit) fail("too many units",prefix);
            items[n++]=p;
        }
    }
    qsort(items,n,sizeof(*items),cmp);
    return n;
}

static void prepare_kernel(void)
{
    printf("Preparing kernel\n");
    WORDS(p,"kernel shared/include " UP "uacpi/include " UP "uacpi/source " PORT "uacpi")
        walk(p,1,kernel_visit);
    WORDS(p,"Makefile abi.S elf64link.h kbuild.c kcompat.h no_s3.c")
        copy(fmt("tools/native_kernel/%s",p),fmt("kernel/%s",p));
    copy(UP "uacpi/LICENSE","kernel/" UP "uacpi/LICENSE");
    WORDS(p,"include/limine.h LICENSE") {
        size_t n=readall(fmt("%s/protocol/%s",deps,p),buf,FILE_LIMIT);
        save(*p=='i' ? "kernel/limine.h" : "kernel/LICENSE-limine-protocol",buf,n);
    }
    struct list sources={0};
    const char *first="kernel/src/drivers/xhci.c";
    if (!known(fmt("kernel/%s",first))) fail("missing kernel unit",first);
    add(&sources,"%s\n",first);
    char *files[512];
    int n=units(files,512,"kernel/kernel/src/",".c");
    for (int i=0;i<n;i++) if (strcmp(files[i]+7,first)) add(&sources,"%s\n",files[i]+7);
    kernel_file("kernel/diagnostics/package_audit_core.c");
    add(&sources,"kernel/diagnostics/package_audit_core.c\n");
    n=units(files,512,"kernel/kernel/src/",".S");
    for (int i=0;i<n;i++) add(&sources,"%s\n",files[i]+7);
    n=units(files,512,"kernel/" UP "uacpi/source/",".c");
    for (int i=0;i<n;i++) add(&sources,"%s\n",files[i]+7);
    WORDS(p,"kernel/probe.c kernel/pro81_sleep_aml.c runtime/work_queue.c runtime/work_worker.c "
            "runtime/work_worker_test.c runtime/sci_test.c") {
        kernel_file(fmt(PORT "uacpi/%s",p));
        add(&sources,PORT "uacpi/%s\n",p);
    }
    if (!system_gcc) add(&sources,"no_s3.c\nabi.S\nva_list.c\n");
    else {
        copy("kernel/linker.ld","kernel/linker.ld");
        put("kernel/kernel.rsp","-std=gnu11 -DSRVROS_SELFHOST -mno-red-zone -mcmodel=kernel "
            "-mno-80387 -mno-mmx -fno-pic -fno-pie -nostdinc -I. -Ishared/include "
            "-Ikernel/include -I/out/sdk/work/include -I../include -I" UP "uacpi/include\n");
        struct list build={0},link={0};
        add(&build,"set -e\ncd /build/sdk/kernel\ncc=" CC "\n");
        add(&link,"-nostdlib -static -T linker.ld -Wl,--gc-sections,--wrap=uacpi_notify_all "
                  "-o srvros.elf\n");
        int index=0;
        WORDS(unit,sources.data) {
            const char *options=starts(unit,"ports/") ? "-DUACPI_REDUCED_HARDWARE -DUACPI_NATIVE_MMIO " : "";
            WORDS(name,"arch/x86_64/fpu.c arch/x86_64/fpu_selftest.c arch/x86_64/signal_context.c "
                       "arch/x86_64/signal_state.c console.c display_access.c memory/mem.c latency.c")
                if (!strcmp(unit,fmt("kernel/src/%s",name))) options="-mno-sse -mno-sse2 ";
            add(&build,"echo KERNELCC %s\n$cc @kernel.rsp %s-c -o obj/k%d.o %s\n",unit,options,index,unit);
            add(&link,"obj/k%d.o\n",index++);
        }
        add(&build,"$cc @link.rsp\necho GCC_KERNEL_READY %d\n",index);
        put("kernel/build.sh",build.data);
        put("kernel/link.rsp",link.data);
    }
    put("kernel/sources",sources.data);
}
