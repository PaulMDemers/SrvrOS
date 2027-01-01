/* Only injected into a disposable Q35 disk. Keep an active desktop alive
 * while a second process drives user-eligible memory through both margins. */
#include <srvros/desk_log.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#define MIB (1024u*1024u)
#define CHUNK (128u*1024u)
#define CHECK(expr) do { if (!(expr)) { desk_log("pressure-probe: failed at %d\n",__LINE__);return 1; } } while (0)

static uint64_t own_bytes(void) {
    struct srv_process_info info;
    uint64_t pid = srv_getpid();
    if (srv_proc_list(SRV_PROC_LIST_BY_PID | pid, &info) <= 0 || info.pid != pid) return 0;
    return info.user_mapped_bytes;
}

static int text_started(void) {
    struct srv_process_info info;
    long index=0;
    while ((index=srv_proc_list(index,&info))>0) {
        if (strstr(info.name,"/Text.app/Contents/bin/") && strcmp(info.state,"exited")) return 1;
    }
    return 0;
}

int main(void) {
    uint64_t start=srv_ticks();
    while (!text_started()) {
        CHECK((uint64_t)srv_ticks()-start<6000);
        srv_sleep_ticks(20);
    }
    srv_sleep_ticks(300);
    unsigned char *blocks[18];
    for (unsigned i=0;i<18;i++) {
        blocks[i]=malloc(CHUNK);
        CHECK(blocks[i]);
        memset(blocks[i],i+1,CHUNK);
    }
    const size_t limit=128u*MIB;
    volatile unsigned char *pages=mmap(NULL,limit,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(pages!=MAP_FAILED);
    long initial=srv_user_memory_available();
    CHECK(initial>=32L*MIB);
    size_t touched=0;
    while (srv_user_memory_available()>12L*MIB && touched<limit) {
        for (unsigned i=0;i<CHUNK;i+=4096) pages[touched+i]=0x75;
        touched+=CHUNK;
    }
    long low=srv_user_memory_available();
    CHECK(low>0 && low<=12L*MIB && touched);
    uint64_t before=own_bytes();
    for (unsigned i=1;i<17;i++) free(blocks[i]);
    uint64_t after=own_bytes();
    CHECK(after && before>=after+MIB);
    desk_log("pressure-probe: released=%llu low=%ld\n",(unsigned long long)(before-after),low);
    srv_sleep_ticks(600);
    for (unsigned i=0;i<CHUNK;i++) CHECK(blocks[0][i]==1 && blocks[17][i]==18);
    for (size_t i=0;i<touched;i+=4096) CHECK(pages[i]==0x75);
    CHECK(!munmap((void *)pages,limit));
    free(blocks[0]);
    free(blocks[17]);
    long recovered=srv_user_memory_available();
    CHECK(recovered>=32L*MIB);
    desk_log("pressure-probe: recovered=%ld\n",recovered);
    return 0;
}
