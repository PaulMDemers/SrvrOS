#include "edimax_trial.h"
#include "http_trial.h"
#include <srvros/sys.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

enum { WIFI_WAIT_US = 30000000, HTTP_WAIT_US = 25000000, RETIRE_WAIT_US = 8000000 };

static long deadline_after(long interval) {
    long now = srv_monotonic_us();
    return now >= 0 && now <= INT64_MAX - interval ? now + interval : -1;
}

static bool wait_turn(long deadline) {
    long now = srv_monotonic_us();
    return now >= 0 && now < deadline && srv_sleep_ticks(1) == 0;
}

static bool wait_wifi(struct srv_wifi_snapshot *snapshot, uint64_t owner,
                      uint64_t generation, uint32_t flags) {
    long deadline = deadline_after(WIFI_WAIT_US);
    do {
        if (srv_wifi_snapshot(owner, snapshot) != SRV_WIFI_OK) continue;
        if (snapshot->flags & SRV_WIFI_FAILED) return false;
        if ((snapshot->flags & flags) == flags &&
            (owner ? snapshot->owner == owner && snapshot->generation == generation :
                     !strcmp(snapshot->adapter, "Edimax USB Wi-Fi"))) return true;
        if (snapshot->flags & SRV_WIFI_CLOSED) return false;
    } while (wait_turn(deadline));
    return false;
}

static bool wait_child(long child, long interval, uint64_t *status) {
    long deadline = deadline_after(interval);
    do {
        long waited = srv_wait((uint64_t)child, status, SRV_WAIT_NOHANG);
        if (waited == child) return true;
        if (waited < 0) return false;
    } while (wait_turn(deadline));
    return false;
}

static bool http_200(const char *path) {
    char bytes[4096];
    int fd = open(path, O_RDONLY);
    if (fd < 0) return false;
    ssize_t count = read(fd, bytes, sizeof(bytes) - 1);
    close(fd);
    if (count < 13) return false;
    bytes[count] = 0;
    const char *body = strstr(bytes, "\r\n\r\n");
    return (!strncmp(bytes, "HTTP/1.0 200 ", 13) || !strncmp(bytes, "HTTP/1.1 200 ", 13)) &&
           body && body + 4 < bytes + count;
}

static bool wait_tcp_retired(void) {
    long deadline = deadline_after(RETIRE_WAIT_US);
    do {
        struct srv_net_status_info net;
        if (srv_net_status_info(&net) != 0 || !net.worker_started) return false;
        if (!net.tcp_connection_count && !net.pending_count) return true;
    } while (wait_turn(deadline));
    return false;
}

static bool run_http(unsigned cycle, uint64_t generation, uint64_t tag) {
    char path[112];
    snprintf(path, sizeof(path), "/work/srvros-work/edimax-release-http-%llu-%u.txt",
        (unsigned long long)tag, cycle);
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    long child = fd < 0 ? -1 : srv_spawn_bg_args_fds("/fat/bin/httpget", "example.com /", 0, fd);
    if (fd >= 0) close(fd);
    uint64_t status = 1;
    bool exited = child > 0 && wait_child(child, HTTP_WAIT_US, &status);
    if (child > 0 && !exited) {
        (void)srv_kill(child);
        (void)wait_child(child, RETIRE_WAIT_US, &status);
    }
    bool http = exited && !status && http_200(path);
    bool retired = wait_tcp_retired();
    printf("edimax-release-http: cycle=%u generation=%llu exited=%u status=%llu http_200=%u tcp_retired=%u path=%s\n",
        cycle, (unsigned long long)generation, (unsigned)exited, (unsigned long long)status,
        (unsigned)http, (unsigned)retired, path);
    return http && retired;
}

int edimax_http_trial_main(void) {
    struct srv_wifi_snapshot snapshot;
    unsigned passed = 0, disconnected = 0;
    long tag = srv_monotonic_us();
    puts("Edimax Demers5 release check. Two connections and HTTP requests, then automatic return.");
    if (tag < 0 || !wait_wifi(&snapshot, 0, 0, SRV_WIFI_READY | SRV_WIFI_CONTROL)) goto finished;
    for (unsigned cycle = 1; cycle <= 2; cycle++) {
        if (!snapshot.owner || !snapshot.generation || snapshot.generation >= UINT64_MAX - 1 ||
            snapshot.count != 1 || !(snapshot.row[0].flags & SRV_WIFI_ROW_SELECTABLE) ||
            strcmp(snapshot.row[0].name, "Demers5")) break;
        struct srv_wifi_select request = {.version=SRV_WIFI_VERSION, .size=sizeof(request),
            .owner=snapshot.owner, .generation=snapshot.generation, .index=snapshot.row[0].index};
        printf("edimax-release-connect: cycle=%u generation=%llu\n", cycle,
            (unsigned long long)request.generation);
        if (srv_wifi_connect(&request) != SRV_WIFI_OK ||
            !wait_wifi(&snapshot, request.owner, request.generation, SRV_WIFI_CONNECTED)) break;
        struct srv_net_status_info net;
        bool dhcp = srv_net_status_info(&net)==0 && net.worker_started && net.dhcp_configured &&
                    net.local_ip && net.router_ip;
        bool ping = dhcp && srv_net_ping(net.router_ip, (uint16_t)(0x4500 + cycle), 200, NULL)==0;
        bool http = run_http(cycle, request.generation, (uint64_t)tag);
        printf("edimax-release-network: cycle=%u dhcp=%u ping=%u\n", cycle, (unsigned)dhcp, (unsigned)ping);
        request.index = SRV_WIFI_NONE;
        uint64_t next = request.generation + (cycle==1);
        bool retired = srv_wifi_disconnect(&request)==SRV_WIFI_OK &&
            wait_wifi(&snapshot, request.owner, next, cycle==1?SRV_WIFI_DISCONNECTED:SRV_WIFI_CLOSED);
        printf("edimax-release-disconnect: cycle=%u verified=%u\n", cycle, (unsigned)retired);
        if (!retired) break;
        disconnected++;
        if (ping && http) passed++;
    }
finished:
    printf("edimax-release-final: disconnected=%u passed=%u\n", disconnected, passed);
    return passed == 2 ? 0 : 1;
}

enum { AIR_REQUESTS = 7, AIR_INTERVAL_US = 5000000, AIR_FILE_BYTES = 4096 };
struct air_file {
    const char *directory;
    unsigned index;
    bool created, verified, internal;
};

static bool session_directory(const char *dir) {
    static const char prefix[] = "/work/srvros-work/Logs/session-";
    if (!dir || strncmp(dir, prefix, sizeof prefix - 1)) return false;
    const char *suffix = dir + sizeof prefix - 1;
    if (strlen(suffix) != 19 || suffix[16] != '-') return false;
    for (unsigned i=0; i<19; i++) {
        char c = suffix[i];
        if (i!=16 && !(c>='0' && c<='9') && !(c>='a' && c<='f')) return false;
    }
    return true;
}

/* Exclusive creation only in the current capture. Leave each sample for
 * independent readback from the unmounted and remounted workspace. */
static void air_file_roundtrip(void *context) {
    struct air_file *sample = context;
    static unsigned char data[AIR_FILE_BYTES];
    char path[112];
    int n = snprintf(path, sizeof path, "%s/%s-%u.bin", sample->directory,
                     sample->internal?"bcm4360":"edimax", sample->index);
    if (n<=0 || (size_t)n>=sizeof path) return;
    for (unsigned i=0; i<sizeof data; i++) data[i]=(unsigned char)(i*31 + (i>>8) + sample->index*17);
    int fd = open(path, O_WRONLY|O_CREAT|O_EXCL, 0600);
    if (fd<0) return;
    bool written = write(fd, data, sizeof data)==sizeof data;
    if (close(fd)!=0 || !written) return;
    sample->created = true;
    fd = open(path, O_RDONLY);
    if (fd<0) return;
    memset(data, 0, sizeof data);
    unsigned char extra;
    bool read_back = read(fd, data, sizeof data)==sizeof data && read(fd, &extra, 1)==0;
    if (close(fd)!=0 || !read_back) return;
    for (unsigned i=0; i<sizeof data; i++)
        if (data[i]!=(unsigned char)(i*31 + (i>>8) + sample->index*17)) return;
    sample->verified = true;
}

/* Keep the automatic probe away from local services. This policy belongs
 * to the test client so other applications can use the LAN normally. */
static bool air_probe_destination(uint32_t ip) {
    struct srv_net_status_info net;
    unsigned first=ip>>24, second=(ip>>16)&255;
    if (!first || first==10 || first==127 || first>=224 || (first==169 && second==254) ||
        (first==100 && second>=64 && second<=127) || (first==172 && second>=16 && second<=31) ||
        (first==192 && second==168)) return false;
    return !srv_net_status_info(&net) && ip!=net.local_ip && ip!=net.router_ip;
}

/* The desktop starts one bounded child per manual association. Check the
 * provider and lease again after each blocking operation and idle gap. */
struct home_link {
    uint64_t owner,generation;
    unsigned index,channel;
    uint32_t local,router;
    bool profiles;
};

static bool home_link_current(struct home_link *link) {
    struct srv_wifi_snapshot v;
    struct srv_net_status_info net;
    const unsigned connected=SRV_WIFI_READY|SRV_WIFI_CONTROL|SRV_WIFI_PERSONAL|SRV_WIFI_CONNECTED;
    if(srv_wifi_snapshot(link->owner,&v)!=SRV_WIFI_OK || !v.owner || !v.generation ||
       v.adapter_count!=1 || strcmp(v.adapter,"Broadcom BCM4360") ||
       v.selected>=v.count || v.count>SRV_WIFI_ROWS ||
       (v.flags!=connected && (v.flags!=(connected|SRV_WIFI_PROFILES) ||
                               !(v.row[v.selected].flags&SRV_WIFI_ROW_SAVED))) ||
       srv_net_status_info(&net) || !net.worker_started || !net.dhcp_configured ||
       !(net.link_flags&SRV_NET_LINK_UP) || !net.local_ip || !net.router_ip)return false;
    if(!link->owner)
        *link=(struct home_link){v.owner,v.generation,v.selected,v.row[v.selected].channel,
                                 net.local_ip,net.router_ip,(v.flags&SRV_WIFI_PROFILES)!=0};
    return link->profiles==((v.flags&SRV_WIFI_PROFILES)!=0) &&
        link->owner==v.owner && link->generation==v.generation &&
        link->index==v.selected && link->channel==v.row[v.selected].channel &&
        link->local==net.local_ip && link->router==net.router_ip;
}

int air_reconnect_main(unsigned cycle) {
    struct home_link link={0};
    if((cycle!=1 && cycle!=2) || !home_link_current(&link) ||
       (cycle==2 && link.channel!=161))return 2;
    unsigned count=cycle==1?1:5;
    long start=srv_monotonic_us();
    if(start<0 || start>INT64_MAX-240000000)return 3;
    for(unsigned i=1;i<=count;i++) {
        if(i>1) {
            long due=deadline_after(30000000);
            if(due<0 || due>start+210000000)return 3;
            long now;
            while((now=srv_monotonic_us())>=0 && now<due)
                if(srv_sleep_ticks(1))return 3;
            if(now<0)return 3;
        }
        if(!home_link_current(&link))return 4;
        uint32_t ip=0;
        bool dns=!srv_net_dns("example.com",&ip) && air_probe_destination(ip);
        unsigned status=dns && home_link_current(&link)?trial_http_get(ip,NULL,NULL):0;
        bool idle=wait_tcp_retired();
        bool same=home_link_current(&link);
        long end=srv_monotonic_us();
        printf("air71-http: cycle=%u generation=%llu channel=%u index=%u dns=%u status=%u idle=%u same=%u span_us=%llu\n",
               cycle,(unsigned long long)link.generation,link.channel,i,(unsigned)dns,status,
               (unsigned)idle,(unsigned)same,(unsigned long long)(end>=start?end-start:0));
        fflush(stdout);
        if(!idle || !same || status!=200 || end<start || end-start>240000000)return 5;
    }
    return 0;
}

/* Exercise the local link between the sixth and seventh requests.
 * One small echo at a time, never catch up with a burst after a delay.
 * Only use this lease's private gateway. Stop on a silent gateway. */
static bool air_gateway_run(bool timed, bool quick) {
    enum { GAP_US=50000 };
    const unsigned target=quick?3:1040, limit=quick?6:1060;
    const long window=quick?5000000:80000000;
    struct srv_net_status_info net;
    if (srv_net_status_info(&net) || !net.worker_started || !net.dhcp_configured ||
        !net.local_ip || net.local_ip==net.router_ip) return false;
    uint32_t router=net.router_ip, local=net.local_ip;
    if (router>>24!=10 && router>>20!=0xac1 && router>>16!=0xc0a8) return false;
    long start=srv_monotonic_us(),due=start;
    if (start<0 || start>INT64_MAX-window-GAP_US) return false;
    unsigned attempts=0,replies=0,misses=0;
    long previous=start,peak=0;
    while (attempts<limit && replies<target && misses<4) {
        long now;
        while ((now=srv_monotonic_us())>=0 && now<due)
            if (srv_sleep_ticks(1)) return false;
        if (now<start || now-start>=window || srv_net_status_info(&net) ||
            !net.worker_started || !net.dhcp_configured || net.router_ip!=router ||
            net.local_ip!=local) break;
        if (now-previous>peak) peak=now-previous;
        previous=now;
        due=now+GAP_US;
        ++attempts;
        if (!srv_net_ping(router,(uint16_t)(0x5100+attempts),25,NULL)) {
            ++replies;
            misses=0;
        } else ++misses;
    }
    long end=srv_monotonic_us();
    if (end<start) return false;
    if (timed) printf("air-gateway-period: first_us=%llu last_us=%llu peak_gap_us=%llu\n",
        (unsigned long long)start,(unsigned long long)previous,(unsigned long long)peak);
    printf("air-gateway: attempts=%u replies=%u span_us=%llu\n",
           attempts,replies,(unsigned long long)(end-start));
    fflush(stdout);
    return replies==target && end-start>=GAP_US*(target-1) && end-start<=window;
}

/* Standalone background client for a manually requested drag comparison. */
int air_gateway_quick_main(void) {
    return air_gateway_run(false,true)?0:1;
}

int air_gateway_trial_main(void) {
    return air_gateway_run(true,false)?0:1;
}

static bool air_http_series(const char *directory, unsigned cycle, bool internal) {
    uint32_t ip = 0;
    if (srv_net_dns("example.com", &ip)!=0 || !air_probe_destination(ip)) return false;
    long start = srv_monotonic_us();
    if (start<0 || start>INT64_MAX-AIR_REQUESTS*AIR_INTERVAL_US) return false;
    unsigned count = cycle==1 ? AIR_REQUESTS : 1;
    for (unsigned i=0; i<count; i++) {
        if (internal && i==AIR_REQUESTS-1 && !air_gateway_run(false,false)) return false;
        long due = start + (long)i*AIR_INTERVAL_US;
        long now;
        while ((now=srv_monotonic_us())>=0 && now<due)
            if (srv_sleep_ticks(1)!=0) return false;
        if (now<0) return false;
        struct air_file sample = {.directory=directory, .internal=internal, .index=cycle==1?i+1:AIR_REQUESTS+1};
        unsigned status = trial_http_get(ip, air_file_roundtrip, &sample);
        bool retired = wait_tcp_retired();
        long end = srv_monotonic_us();
        printf("air-http: cycle=%u index=%u start_us=%llu end_us=%llu status=%u written=%u reopened=%u tcp_idle=%u\n",
            cycle, sample.index, (unsigned long long)now, (unsigned long long)end, status,
            (unsigned)sample.created, (unsigned)sample.verified, (unsigned)retired);
        fflush(stdout);
        if (end<now || status!=200 || !sample.verified || !retired) return false;
    }
    return true;
}

int air_home_http_main(const char *directory, unsigned cycle) {
    if (!session_directory(directory) || (cycle!=1 && cycle!=2)) return 2;
    return air_http_series(directory,cycle,true)?0:3;
}

static bool wait_replacement(struct srv_wifi_snapshot *s, uint64_t old) {
    long deadline = deadline_after(150000000);
    do {
        if (srv_wifi_snapshot(0,s)==SRV_WIFI_OK && s->owner && s->owner!=old &&
            (s->flags & (SRV_WIFI_READY|SRV_WIFI_CONTROL))==(SRV_WIFI_READY|SRV_WIFI_CONTROL))
            return true;
    } while (wait_turn(deadline));
    return false;
}

int air_edimax_replug_main(const char *directory, bool surprise) {
    struct srv_wifi_snapshot s;
    if (!session_directory(directory) || !wait_wifi(&s,0,0,SRV_WIFI_READY|SRV_WIFI_CONTROL)) return 1;
    for (unsigned cycle=1; cycle<=2; cycle++) {
        if (!s.owner || !s.generation || s.adapter_count!=1 || strcmp(s.adapter,"Edimax USB Wi-Fi") ||
            s.count!=1 || s.row[0].channel!=161 || !(s.row[0].flags & SRV_WIFI_ROW_SELECTABLE) ||
            strcmp(s.row[0].name,"Demers5")) return 1;
        struct srv_wifi_select req = {.version=SRV_WIFI_VERSION, .size=sizeof req,
            .owner=s.owner, .generation=s.generation, .index=s.row[0].index};
        printf("air-http-connect: cycle=%u owner=%llu generation=%llu\n", cycle,
               (unsigned long long)req.owner,(unsigned long long)req.generation);
        /* Recovery must reconnect without help from this client. */
        if ((!surprise || cycle==1) && srv_wifi_connect(&req)!=SRV_WIFI_OK) return 1;
        if (!wait_wifi(&s,req.owner,req.generation,SRV_WIFI_CONNECTED)) return 1;
        if (surprise && cycle==1) {
            if (!wait_replacement(&s,req.owner)) return 1;
            continue;
        }
        bool passed = air_http_series(directory,cycle,false);
        /* A failed first workload closes through process exit. Only a
         * completed series may request the interactive replacement. */
        if (!passed) return 1;
        req.index = SRV_WIFI_NONE;
        if (srv_wifi_disconnect(&req)!=SRV_WIFI_OK || !wait_wifi(&s,req.owner,req.generation,SRV_WIFI_CLOSED))
            return 1;
        printf("air-http-disconnect: cycle=%u passed=%u\n",cycle,(unsigned)passed);
        if (cycle==1 && !wait_replacement(&s,req.owner)) return 1;
    }
    return 0;
}
