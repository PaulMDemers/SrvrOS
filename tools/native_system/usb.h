/* Raw removable-media image. All LBAs count 512-byte sectors. Leave
 * 1 MiB at each end for the protective MBR, GPT and backup GPT. */
enum {
    SECTOR = 512, DISK = 208*2048, ESP = 2048, SPACE = DISK-2*ESP,
    FAT_SIZE = 832, RESERVED = 32, DATA = RESERVED+2*FAT_SIZE,
    SPC = 4, CLUSTER = SECTOR*SPC, CLUSTERS = (SPACE-DATA)/SPC
};

static uint32_t gpt_crc(const unsigned char *p, unsigned n) {
    uint32_t crc = 0xffffffff;
    while (n--) {
        crc ^= *p++;
        for (int i=0; i<8; i++)
            crc = (crc>>1) ^ ((crc&1) ? 0xedb88320U : 0);
    }
    return ~crc;
}

static void gpt_header(unsigned lba, unsigned alternate, unsigned entries, unsigned crc) {
    unsigned char *p = image + lba*SECTOR;
    /* Stable disk and partition GUIDs for a reproducible live image. */
    static const unsigned char guid[16] = {
        0x63,0xbd,0x94,0x19,0x06,0x0e,0x22,0x47,0x9d,0xeb,0x05,0x69,0x8b,0x2f,0x0d,0x17
    };
    memcpy(p,"EFI PART",8);
    le32(p+8,0x10000);
    le32(p+12,92);
    /* The image is zero-filled. High halves of all LBAs remain zero. */
    le32(p+24,lba);
    le32(p+32,alternate);
    le32(p+40,34);
    le32(p+48,DISK-34);
    memcpy(p+56,guid,16);
    le32(p+72,entries);
    le32(p+80,128);
    le32(p+84,128);
    le32(p+88,crc);
    le32(p+16,gpt_crc(p,92));
}

static void partition_table(void) {
    unsigned char *mbr = image+446;
    mbr[2]=2;
    mbr[4]=0xee;
    memset(mbr+5,0xff,3);
    le32(mbr+8,1);
    le32(mbr+12,DISK-1);
    le16(image+510,0xaa55);

    unsigned char *p = image+2*SECTOR;
    static const unsigned char ids[32] = {
        0x28,0x73,0x2a,0xc1,0x1f,0xf8,0xd2,0x11,0xba,0x4b,0x00,0xa0,0xc9,0x3e,0xc9,0x3b,
        0xe3,0x89,0xad,0xc6,0x58,0x38,0x57,0x48,0x82,0x33,0x6e,0xfc,0x52,0xa0,0x4e,0x6a
    };
    memcpy(p,ids,32);
    le32(p+32,ESP);
    le32(p+40,ESP+SPACE-1);
    const char *name = "SrvrOS EFI";
    for (unsigned i=0; name[i]; i++) le16(p+56+2*i,name[i]);
    memcpy(image+(DISK-33)*SECTOR,p,32*SECTOR);
    unsigned crc = gpt_crc(p,32*SECTOR);
    gpt_header(1,DISK-1,2,crc);
    gpt_header(DISK-1,1,DISK-33,crc);
}

static void fat32_header(unsigned char *p, unsigned next) {
    p[0]=0xeb; p[1]=0x58; p[2]=0x90;
    memcpy(p+3,"SRVROS  ",8);
    le16(p+11,SECTOR);
    p[13]=SPC;
    le16(p+14,RESERVED);
    p[16]=2;
    p[21]=0xf8;
    le16(p+24,63);
    le16(p+26,255);
    le32(p+28,ESP);
    le32(p+32,SPACE);
    le32(p+36,FAT_SIZE);
    le32(p+44,2);
    le16(p+48,1);
    le16(p+50,6);
    p[64]=0x80;
    p[66]=0x29;
    le32(p+67,0x53525652);
    memcpy(p+71,"SRVROS     FAT32   ",19);
    le16(p+510,0xaa55);

    unsigned char *info = p+SECTOR;
    le32(info,0x41615252);
    le32(info+484,0x61417272);
    le32(info+488,CLUSTERS-(next-2));
    le32(info+492,next <= CLUSTERS+1 ? next : 0xffffffff);
    le16(info+510,0xaa55);
    le16(p+3*SECTOR-2,0xaa55);
    memcpy(p+6*SECTOR,p,3*SECTOR);
}

/* The two long filenames each fit in one VFAT entry (13 UTF-16 units). */
static void long_name(unsigned char *entry, const char *name, const char *alias) {
    static const unsigned char pos[] = {1,3,5,7,9,14,16,18,20,22,24,28,30};
    unsigned n = strlen(name);
    if (n > 13) fail(name);
    unsigned char check = 0;
    for (unsigned i=0;i<11;i++) check = ((check>>1)|(check<<7))+alias[i];
    entry[0]=0x41;
    entry[11]=0x0f;
    entry[13]=check;
    for (unsigned i=0;i<13;i++)
        le16(entry+pos[i],i<=n ? (unsigned char)name[i] : 0xffff);
}

static unsigned char *usb_fat;

/* File data, including the ustar archive, goes straight to its final
 * clusters. Register the chain only after its actual length is known. */
static void usb_file(unsigned char *entry, const char *alias, const char *name,
                     const char *source) {
    unsigned start = offset;
    if (source) {
        unsigned len = file_size(source);
        load(source,reserve(len,1),len);
    } else {
        initramfs();
    }
    unsigned length = offset-start;
    unsigned first = 2+(start-(ESP+DATA)*SECTOR)/CLUSTER;
    unsigned count = (length+CLUSTER-1)/CLUSTER;
    if (!count || first+count > CLUSTERS+2) fail("USB partition full");
    for (unsigned i=0; i<count; i++)
        le32(usb_fat+4*(first+i),i+1==count ? 0x0fffffff : first+i+1);
    if (name) {
        long_name(entry,name,alias);
        entry+=32;
    }
    fat_entry(entry,alias,0,first,length);
    offset=start+count*CLUSTER;
}

static void usb_directory(unsigned char *entry, const char *name, unsigned char *dir,
                          unsigned cluster, unsigned parent) {
    fat_entry(entry,name,1,cluster,0);
    fat_entry(dir,".          ",1,cluster,0);
    fat_entry(dir+32,"..         ",1,parent,0);
}

static void build_usb(void) {
    if (DISK*SECTOR > CAP || (CLUSTERS+2)*4 > FAT_SIZE*SECTOR || CLUSTERS < 65525)
        fail("invalid USB geometry");
    unsigned char *esp = image + ESP*SECTOR;
    usb_fat = esp+RESERVED*SECTOR;
    le32(usb_fat,0x0ffffff8);
    for (unsigned i=1;i<=6;i++) le32(usb_fat+4*i,0x0fffffff);

    unsigned char *root = esp+DATA*SECTOR;
    unsigned char *efi = root+CLUSTER, *fallback = efi+CLUSTER;
    unsigned char *boot = fallback+CLUSTER, *limine = boot+CLUSTER;
    memcpy(root,"SRVROS     ",11);
    root[11]=8;
    usb_directory(root+32,"EFI        ",efi,3,0);
    usb_directory(efi+64,"BOOT       ",fallback,4,3);
    usb_directory(root+64,"BOOT       ",boot,5,0);
    usb_directory(boot+64,"LIMINE     ",limine,6,5);
    offset=(ESP+DATA)*SECTOR+5*CLUSTER;
    usb_file(fallback+64,"BOOTX64 EFI",NULL,"BOOTX64.EFI");
    usb_file(limine+64,"LIMINE~1CON","limine.conf","limine.conf");
    usb_file(boot+96,"SRVROS  ELF",NULL,"../kernel/srvros.elf");
    usb_file(boot+128,"INITRA~1TAR","initramfs.tar",NULL);

    unsigned used = (offset-(ESP+DATA)*SECTOR)/CLUSTER;
    fat32_header(esp,used+2);
    memcpy(usb_fat+FAT_SIZE*SECTOR,usb_fat,FAT_SIZE*SECTOR);
    partition_table();
    offset=DISK*SECTOR;
    printf("USB GPT FAT32 EFI/BOOT/BOOTX64.EFI, %u clusters used of %u\n",used,CLUSTERS);
}
