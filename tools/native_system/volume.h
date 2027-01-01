/* Build an ASCII-named exFAT volume in the initramfs member itself.
 * The root, bitmap and upcase table occupy one FAT cluster each.
 * All other streams are contiguous, with no FAT chain. */
/* Leave room for the loader, kernel and tar overhead on the 208 MiB
 * medium. The source tree now needs more than 80 MiB even with TinyCC.
 * GCC's smaller stripped programs leave more room for source growth. */
#ifdef SRVROS_SYSTEM_GCC
#define VOLUME (96u * 1024 * 1024)
#elif defined(SRVROS_SELFHOST)
#define VOLUME (108u * 1024 * 1024)
#else
#define VOLUME (112u * 1024 * 1024)
#endif
#define BUILD_VOLUME (512u * 1024 * 1024)
#define PREFIX_MAX (192u * 1024 * 1024 - VOLUME)
static unsigned heap_sector;
static unsigned cluster_bytes, clusters, limit;
static unsigned char *vol;
static unsigned next_cluster = 5;
struct directory {
    char path[192];
    unsigned char *data;
    unsigned used, capacity;
};
static struct directory dirs[384];
static unsigned ndirs = 1;

static unsigned char *cluster(unsigned n) {
    return vol + heap_sector*512 + (n-2)*cluster_bytes;
}

static unsigned allocate(unsigned bytes) {
    if (!bytes) return 0;
    unsigned first = next_cluster;
    next_cluster += (bytes + cluster_bytes-1)/cluster_bytes;
    if (next_cluster > clusters+2 || heap_sector*512+(next_cluster-2)*cluster_bytes > limit)
        fail("volume capacity exceeded");
    return first;
}

static uint16_t add16(uint16_t v, unsigned byte) {
    return ((v >> 1) | (v << 15)) + byte;
}

static void entry(struct directory *d, const char *name, unsigned first,
                  unsigned length, int directory) {
    unsigned n = strlen(name);
    if (!n || n > 255) fail(name);
    unsigned bytes = (2+(n+14)/15)*32;
    if (d->used%cluster_bytes + bytes > cluster_bytes) {
        while (d->used%cluster_bytes) {
            d->data[d->used] = 1;
            d->used += 32;
        }
    }
    if (d->used+bytes > d->capacity) fail(d->path);
    unsigned char *p = d->data+d->used;
    d->used += bytes;
    p[0] = 0x85;
    p[1] = bytes/32 - 1;
    p[4] = directory ? 0x10 : 0x20;
    p[32] = 0xc0;
    p[33] = length ? 3 : 1;
    p[35] = n;
    le32(p+40,length);
    le32(p+52,first);
    le32(p+56,length);
    uint16_t hash = 0, sum = 0;
    for (unsigned i=0; i<n; i++) {
        unsigned char c = name[i];
        if (c<32 || c>=127 || strchr("\"*/:<>?\\|", c)) fail(name);
        unsigned char *slot = p+64+32*(i/15);
        slot[0] = 0xc1;
        slot[2+2*(i%15)] = c;
        if (c>='a' && c<='z') c -= 32;
        hash = add16(add16(hash,c),0);
    }
    le16(p+36,hash);
    for (unsigned i=0; i<bytes; i++)
        if (i!=2 && i!=3) sum = add16(sum,p[i]);
    le16(p+2,sum);
}

static struct directory *directory(char *path) {
    for (unsigned i=0; i<ndirs; i++)
        if (!strcmp(path,dirs[i].path)) return &dirs[i];
    char *slash = strrchr(path,'/');
    if (slash) *slash = 0;
    struct directory *parent = slash ? directory(path) : dirs;
    if (slash) *slash = '/';
    if (ndirs == sizeof dirs / sizeof dirs[0] || strlen(path)>=sizeof dirs[0].path) fail(path);
    struct directory *d = &dirs[ndirs++];
    strcpy(d->path,path);
    /* Space for new kernel objects and a few larger source directories. */
    unsigned unit = cluster_bytes == 8192 ? 16384 : cluster_bytes;
    d->capacity = (!strcmp(path,"sdk/kernel/obj") || !strcmp(path,"sdk/kernel/kernel/src") ||
                   !strcmp(path,"sdk/kernel/kernel/src/drivers") || !strcmp(path,"sdk/kernel/kernel/include/srvros") ||
                   !strcmp(path,"sdk/system/mbedtls/library") ||
                   !strcmp(path,"sdk/system/git") || !strcmp(path,"sdk/system/curl/lib") ||
                   !strcmp(path,"bin") || !strcmp(path,"sdk/include") ||
                   !strcmp(path,"sdk/include/srvros")) ? 5*unit : unit;
    unsigned first = allocate(d->capacity);
    entry(parent,slash ? slash+1 : path,first,d->capacity,1);
    d->data = cluster(first);
    return d;
}

static uint32_t checksum(unsigned char *p, unsigned n, int boot) {
    uint32_t sum = 0;
    for (unsigned i=0; i<n; i++)
        if (!boot || (i!=106 && i!=107 && i!=112))
            sum = ((sum >> 1) | (sum << 31)) + p[i];
    return sum;
}

static unsigned volume(unsigned char *p, int workspace) {
    unsigned bytes = workspace ? BUILD_VOLUME : VOLUME;
    limit = workspace ? PREFIX_MAX : VOLUME;
    unsigned fat_sectors = workspace ? 512 : 256;
    heap_sector = 24 + fat_sectors;
    cluster_bytes = workspace ? 8192 : 4096;
    clusters = (bytes-heap_sector*512)/cluster_bytes;
    if (clusters + 2 > fat_sectors * 128 || (clusters + 7)/8 > cluster_bytes) fail("exFAT geometry");
    next_cluster = 5;
    ndirs = 1;
    memset(dirs,0,sizeof dirs);
    vol = p;
    unsigned char *root = cluster(4), *up = cluster(3), *bitmap = cluster(2);
    dirs[0].data = root;
    dirs[0].capacity = cluster_bytes;
    dirs[0].used = 64;
    if (workspace) {
        char ko[]="sdk/kernel/obj", so[]="sdk/system/obj", bin[]="sdk/system/bin";
        directory(ko);
        directory(so);
        directory(bin);
    } else {
        char logdir[] = "var/log";
        directory(logdir);
        directory("home");
        directory("tmp");
    }
    FILE *f = fopen(workspace ? "inputs" : "files","r");
    if (!f) fail("files");
    char line[512];
    while (fgets(line,sizeof line,f)) {
        char *dst = strchr(line,' '), *end = strchr(line,'\n');
        if (!dst || !end) fail("bad file list");
        *dst++ = *end = 0;
        char *name = strrchr(dst,'/');
        if (!name) fail(dst);
        *name++ = 0;
        struct directory *parent = directory(dst);
        unsigned len = file_size(line);
        unsigned first = allocate(len);
        entry(parent,name,first,len,0);
        if (len) load(line,cluster(first),len);
    }
    if (ferror(f) || fclose(f)) fail("file list");
    printf("exFAT %u clusters used of %u\n",next_cluster-2,clusters);
    for (unsigned i=0; i<next_cluster-2; i++) bitmap[i/8] |= 1u<<(i%8);
    root[0] = 0x81;
    le32(root+20,2);
    le32(root+24,(clusters+7)/8);
    le16(up,65535);
    le16(up+2,97);
    for (int i=0; i<26; i++) le16(up+4+i*2,'A'+i);
    le16(up+56,65535);
    le16(up+58,65536-123);
    root[32] = 0x82;
    le32(root+36,checksum(up,60,0));
    le32(root+52,3);
    le32(root+56,60);
    le32(p+24*512,0xfffffff8);
    memset(p+24*512+4,255,16);
    memcpy(p,"\xeb\x76\x90" "EXFAT   ",11);
    le32(p+72,bytes/512);
    le32(p+80,24);
    le32(p+84,fat_sectors);
    le32(p+88,heap_sector);
    le32(p+92,clusters);
    le32(p+96,4);
    le32(p+100,0x53525652);
    le16(p+104,256);
    p[108]=9; p[109]=workspace ? 4 : 3; p[110]=1; p[111]=128;
    p[112]=(next_cluster-2)*100/clusters;
    for (int i=1; i<=9; i++) le16(p+i*512-2,0xaa55);
    uint32_t sum = checksum(p,11*512,1);
    for (int i=11*512; i<12*512; i+=4) le32(p+i,sum);
    memcpy(p+12*512,p,12*512);
    return workspace ? heap_sector*512+(next_cluster-2)*cluster_bytes : bytes;
}
