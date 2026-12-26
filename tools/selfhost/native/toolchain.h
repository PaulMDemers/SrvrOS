/* Build the compiler, tools and both loader recipes from release sources. */
#define CC "/build/sdk/bootstrap/workcc"
#define TCC "bootstrap/tinycc/"
#define LIM PORT "limine/"
#define TCC_UNITS "libtcc tccpp tccgen tccelf tccrun "

static void tinycc(void)
{
    unpack("tinycc/tcc-0.9.27.tar.bz2","de23af78fca90ce32dff2dd45b3432b2334740bb9bb7b05bf60fdbfc396ceb9c");
    WORDS(p,"COPYING libtcc.c libtcc.h elf.h stab.h stab.def tcc.h tcctok.h tccpp.c tccgen.c "
            "tccelf.c tccrun.c tccasm.c i386-asm.c i386-asm.h i386-tok.h x86_64-asm.h "
            "x86_64-gen.c x86_64-link.c lib/va_list.c lib/libtcc1.c")
        extract(p,fmt(TCC "%s",leaf(p)));
    apply_patch(PORT "tinycc/srvros.patch",TCC);
    copy(PORT "tinycc/cc.c",TCC "cc.c");
    put(TCC "config.h",fmt("%s\n#undef ONE_SOURCE\n#define ONE_SOURCE 0\n",text(PORT "tinycc/config.h")));
    WORDS(p,"stdarg.h stdbool.h stddef.h") {
        extract(fmt("include/%s",p),fmt("include/%s",p));
        extract(fmt("include/%s",p),fmt("bios/%s",p));
    }
    copy(PORT "tinycc/stdint.h","include/stdint.h");
    extract("COPYING","COPYING");
    extract("COPYING","ar/COPYING");
    extract("COPYING","elftools/COPYING");
    extract("elf.h","ar/ar_elf.h");
    extract("elf.h","elftools/elf64.h");
    extract("elf.h","kernel/kelf.h");
    extract("lib/va_list.c","kernel/va_list.c");
    edit("kernel/va_list.c","        abort();","        __asm__ volatile(\"ud2\");");
    extract("lib/libtcc1.c","bios/runtime.s2.c");
    extract("tcctools.c","ar/ar.c");
    readall("ar/ar.c",buf,FILE_LIMIT);
    char *cut=strstr(buf,"/* Returns 1 if s contains");
    if (!cut) fail("archive tool prefix","tcctools.c");
    *cut=0;
    replace("#include \"tcc.h\"","#include \"ar_elf.h\"");
    char *prefix=fmt("%s",buf);
    put("ar/ar.c",fmt("%s%s",prefix,text(PORT "ar/ar.c")));
    copy(PORT "elftools/elftools.c","elftools/elftools.c");

    for (int i=0; i<total; i++) if (starts(names[i],TCC) &&
            (ends(names[i],".h") || ends(names[i],".def")))
        clone_file(names[i],fmt("i386/%s",leaf(names[i])));
    edit("i386/config.h","TCC_TARGET_X86_64","TCC_TARGET_I386");
    copy(LIM "cc32.c","i386/cc32.c");
    copy(LIM "ld32.c","i386/ld32.c");
    struct list mk={0};
    add(&mk,"CC = " CC "\n\nall: step1\nstep1:\n");
    const char *units="cc32 " TCC_UNITS "i386-gen i386-link i386-asm tccasm";
    WORDS(p,units) {
        char *path=fmt("i386/%s.c",p);
        if (!known(path)) {
            if (known(fmt(TCC "%s.c",p))) clone_file(fmt(TCC "%s.c",p),path);
            else extract(leaf(path),path);
        }
        add(&mk,"\t$(CC) -c -o %s.o %s.c\n",p,p);
    }
    add(&mk,"\t$(CC) -o cc32");
    WORDS(p,units) add(&mk," %s.o",p);
    add(&mk,"\n\t$(CC) -I. -I../kernel -I../kernel/kernel/include -o ld32 ld32.c ../kernel/kernel/src/sha256.c\n"
            "\t$(CC) -o limlzpack limlzpack.c\n");
    put("i386/Makefile",mk.data);
}

static void gmake(void)
{
    unpack("gmake/make-4.4.1.tar.gz","dd16fb1d67bfab79a72f5e8390735c49e3e8e70b4945a15ab1f81ddb78658fb3");
    const char *core="commands.c default.c dir.c expand.c file.c function.c getopt.c getopt1.c "
        "guile.c hash.c implicit.c job.c load.c loadapi.c main.c misc.c output.c posixos.c "
        "read.c remake.c remote-stub.c rule.c shuffle.c signame.c strcache.c variable.c version.c vpath.c";
    const char *lib="alloca.c concat-filename.c findprog-in.c glob.c";
    WORDS(p,fmt("%s commands.h debug.h dep.h filedef.h getopt.h gettext.h gnumake.h hash.h "
                "job.h makeint.h mkconfig.h mkcustom.h os.h output.h rule.h shuffle.h variable.h",core))
        extract(fmt("src/%s",p),fmt("gmake/%s",p));
    WORDS(p,fmt("%s concat-filename.h filename.h findprog.h",lib))
        extract(fmt("lib/%s",p),fmt("gmake/%s",p));
    extract("lib/glob.in.h","gmake/glob.h");
    apply_patch(PORT "gmake/srvros.patch","gmake/");
    WORDS(p,"COPYING LGPL-2 LGPL-2.1 LGPL-3") copy(fmt(UP "gmake/%s",p),fmt("gmake/%s",p));
    WORDS(p,"config.h alloca.h srvros.c smoke.mk probe.c") copy(fmt(PORT "gmake/%s",p),fmt("gmake/%s",p));
    struct list script={0};
    add(&script,"set -e");
    int i=0;
    WORDS(p,fmt("%s %s srvros.c",core,lib)) {
        if (!(i%6)) add(&script,"\n" CC " -DHAVE_CONFIG_H -I. -r -o part%d.o",i/6);
        add(&script," %s",p);
        i++;
    }
    add(&script,"\n" CC " -o gmake");
    for (int j=0; j<i; j+=6) add(&script," part%d.o",j/6);
    put("gmake/build.sh",fmt("%s\n",script.data));
}

static void nasm(void)
{
    unpack("nasm/nasm-2.10.09.tar.xz","9ffd9f910c783ee798cf2986cec01ebeeb01ba0ecacef64d2d4bea927c41fbf2");
    WORDS(p,"disasm.c sync.c insnsd.c insnsn.c regs.c regdis.c LICENSE")
        extract(p,fmt("elftools/%s",p));
    edit("elftools/insnsd.c","itemplate instrux[]","itemplate instrux[3928]");
    extract("LICENSE","nasm/LICENSE");
    for (unsigned i=0; i<entries; i++) {
        struct member *m=&members[i];
        if (ends(m->name,".h") && (!strchr(m->name,'/') || starts(m->name,"output/")))
            save(fmt("nasm/%s",m->name),m->data,m->size);
    }
    copy(LIM "nasm-config.h","nasm/config.h");
    struct list mk={0};
    add(&mk,"CC = " CC "\n\nall: step1\nstep1:");
    int i=0;
    WORDS(p,text(LIM "nasm.files")) {
        extract(p,fmt("nasm/%s",p));
        if (!(i%5)) add(&mk,"\n\t$(CC) -DHAVE_CONFIG_H -I. -Ioutput -r -o n%d.o",i);
        add(&mk," %s",p);
        i++;
    }
    add(&mk,"\n\t$(CC) -o nasm");
    for (int j=0; j<i; j+=5) add(&mk," n%d.o",j);
    put("nasm/Makefile",fmt("%s\n",mk.data));
    edit("nasm/nasm.c","if (i != maxbits)","if (i != maxbits && strcmp(ofmt->shortname, \"elf32\"))");
}

static void loader(int efi)
{
    const char *gcc_flags="-mno-red-zone -mno-sse -fPIC -fno-jump-tables "
        "-I/out/sdk/work/include -I. -Iinc -Ilibc-compat -DUEFI -DCOM_OUTPUT=1 -DE9_OUTPUT=1";
    const char *dir=efi ? "uefi" : "bios";
    const char *files=text(fmt(LIM "%s.files",dir));
    struct list objs={0},mk={0};
    int step=0;
    if (efi) {
        copy(LIM "pe64.c","uefi/pe64.c");
        clone_file("kernel/va_list.c","uefi/va_list.c");
        for (int i=0; i<total; i++) if (starts(names[i],"bios/") && ends(names[i],".h"))
            clone_file(names[i],fmt("uefi/%s",names[i]+5));
        add(&mk,"step1:\n\t$(CC) -I../kernel -o pe64 pe64.c\n");
        step++;
    } else {
        extract("COPYING","system/LICENSE");
        extract("tools/limlzpack.c","i386/limlzpack.c");
        WORDS(p,"cd/bootsect.asm cd/read_2k_sectors.asm gdt.asm decompressor.asm")
            extract(fmt("stage1/%s",p),fmt("bios/%s",leaf(p)));
        for (unsigned i=0; i<entries; i++) {
            struct member *m=&members[i];
            if (starts(m->name,"common/") && ends(m->name,".h"))
                save(fmt("bios/%s",m->name+7),m->data,m->size);
        }
        copy(UP "limine/limine.h","bios/limine.h");
        size_t n=readall("bios/limine.h",buf,FILE_LIMIT);
        check_digest("limine.h",buf,n,"bf0f2aff9395fe158c7268498dff8841d700c5544ee987a2b80294adae4deeec");
    }
    WORDS(p,efi ? "abi.asm calls.h compat.asm stdint.h" :
                  "boot.c compat.asm config.h limits.h stdalign.h stdint.h stdnoreturn.h")
        copy(fmt(LIM "%s/%s",dir,p),fmt("%s/%s",dir,p));
    WORDS(p,files) {
        char *dst=fmt("%s/%s",dir,p);
        if (!known(dst)) {
            char *bios=fmt("bios/%s",p);
            if (efi && known(bios)) clone_file(bios,dst);
            else extract(fmt("common/%s",p),dst);
        }
        char *stem=fmt("%s",leaf(p));
        char *ext=strstr(stem,".asm");
        if (!ext) ext=strrchr(stem,'.');
        if (!ext) fail("loader unit",p);
        *ext=0;
        if (!step) add(&mk,"step1:\n");
        else if (!(step%24)) add(&mk,"step%d: step%d\n",step/24+1,step/24);
        step++;
        add(&objs,"%s.o\n",stem);
        if (ends(p,".c")) {
            if (efi && system_gcc) add(&mk,"\t$(CC) %s -c -o %s.o %s\n",gcc_flags,stem,p);
            else if (efi) add(&mk,"\t$(CC) -mno-sse -I. -Iinc -Ilibc-compat -DUEFI -DCOM_OUTPUT=1 -DE9_OUTPUT=1 -c -o %s.o %s\n",stem,p);
            else add(&mk,"\t../i386/cc32 %s %s.o\n",p,stem);
        } else add(&mk,"\t../nasm/nasm -f %s -o %s.o %s\n",
                   efi ? "elf64 -DX86_64_TARGET -DUEFI" : "elf32 -DIA32_TARGET -DBIOS",stem,p);
    }
    apply_patch(fmt(LIM "%s.patch",dir),fmt("%s/",dir));
    add(&mk,efi ? "\t./pe64\n" :
        "\t../i386/ld32\n\t../i386/limlzpack stage2.bin stage2.bin.limlz\n"
        "\t../nasm/nasm -f bin -o decompressor.bin decompressor.asm\n"
        "\t../nasm/nasm -f bin -o ../system/limine-bios-cd.bin bootsect.asm\n");
    if (efi && system_gcc) {
        copy("tools/developer/selector.c","uefi/selector.c");
        add(&mk,"selector: all\n\t$(CC) %s -I../kernel/kernel/include -c -o selector.o selector.c\n"
                "\t./pe64 --selector\n",gcc_flags);
    }
    put(fmt("%s/objects",dir),objs.data);
    put(fmt("%s/Makefile",dir),fmt("CC = " CC "\n\nall: step%d\n%s",(step+23)/24,mk.data));
}

static void prepare_tools(void)
{
    tinycc();
    gmake();
    nasm();
    unpack("limine/limine-11.4.1.tar.gz","25ce7ed70ad9878e5e68d47f76a314e87ec03498b45d083f24e303a4e7002f16");
    loader(0);
    loader(1);
    unpack("picoefi/picoefi-f8a9b101.tar.gz","7451be30884811599d8d2b7106c58455c1bc7c0d9c32f52bd36850299f43a35c");
    extract("COPYING","uefi/COPYING");
    for (unsigned i=0; i<entries; i++) {
        struct member *m=&members[i];
        if (starts(m->name,"inc/")) save(fmt("uefi/%s",m->name),m->data,m->size);
    }
}
