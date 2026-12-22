#include <srvros/wifi_service.h>
#include <srvros/mt76_peer5.h>
static struct provider {
    uint64_t id;
    struct wifi_service_provider ops;
    union {
        struct mt76_selection snapshot;
        struct wifi_observation catalog[WIFI_OBSERVATION_MAX];
    };
    unsigned catalog_count;
    struct mt76_selection_choice choice;
    struct wifi_service_command command;
    uint64_t commands,failed_connect;
    unsigned connection_state;
    int8_t scan_dbm[SRV_WIFI_ROWS];
    uint8_t link;
    bool controlled, processing, scanning,personal;
    struct srv_wifi_join join;
    unsigned provisioned,saved,offline,manage,manage_index;
    bool profiles,storage_error,remember;
    bool *connect_requested;
    bool selected;
} providers[SRV_WIFI_ADAPTERS];
static uint64_t serial;
static struct wifi_service_counts counts;
static void increment(uint64_t *v){if(*v!=UINT64_MAX)(*v)++;}
void wifi_service_counts(struct wifi_service_counts *out){if(out)*out=counts;}
static void scrub(void *p,size_t n){volatile uint8_t *v=p;while(n--)*v++=0;}
static struct provider *find(uint64_t id){
    for(unsigned i=0;i<SRV_WIFI_ADAPTERS;i++)if(id && providers[i].id==id)return &providers[i];
    return NULL;
}
static void prune(void){
    for(unsigned i=0;i<SRV_WIFI_ADAPTERS;i++)if(providers[i].id && !providers[i].ops.present(providers[i].ops.context)){increment(&counts.removed);scrub(&providers[i],sizeof providers[i]);}
}
static struct provider *vacant(const struct wifi_service_provider *ops){
    prune();
    struct provider *available=NULL;
    for(unsigned i=0;i<SRV_WIFI_ADAPTERS;i++){
        if(providers[i].id && providers[i].ops.context==ops->context)return NULL;
        if(!available && !providers[i].id)available=&providers[i];
    }
    if(!available || serial==UINT64_MAX)return NULL;
    return available;
}
uint64_t wifi_service_publish_scanning(const struct wifi_service_provider *ops){
    if(!ops || !ops->context || !ops->label || !*ops->label || !ops->present ||
       !ops->present(ops->context))return 0;
    struct provider *p=vacant(ops);
    if(!p)return 0;
    p->ops=*ops;
    p->scanning=true;
    p->id=++serial;
    increment(&counts.published);
    return p->id;
}
uint64_t wifi_service_publish_observations(const struct wifi_service_provider *ops,
        const struct wifi_observation *rows,unsigned count){
    if(!ops || !ops->context || !ops->label || !*ops->label || !ops->present ||
       !rows || !count || count>WIFI_OBSERVATION_MAX || !ops->present(ops->context))return 0;
    for(unsigned i=0;i<count;i++){
        const struct wifi_observation *r=&rows[i];
        if(!r->observations || !r->channel || r->channel>196 || r->size>32 ||
           r->hidden!=(r->size==0))return 0;
    }
    struct provider *p=vacant(ops);
    if(!p || !ops->present(ops->context))return 0;
    for(unsigned i=0;i<count;i++)p->catalog[i]=rows[i];
    p->catalog_count=count;
    p->ops=*ops;
    p->id=++serial;
    increment(&counts.published);
    return p->id;
}
uint64_t wifi_service_publish_personal(const struct wifi_service_provider *ops,
        const struct wifi_observation *rows,unsigned count){
    _Static_assert(SRV_WIFI_ROWS<=MT76_SCAN_BATCH_ROWS,"selection capacity");
    if(!ops || !ops->context || !ops->label || !*ops->label || !ops->present ||
       !rows || count>SRV_WIFI_ROWS || !ops->present(ops->context))return 0;
    for(unsigned i=0;i<count;i++){
        const struct wifi_observation *r=&rows[i];
        if(!r->channel || r->channel>196 || !r->size || r->size>32 || !r->observations ||
           r->hidden || r->conflict || !r->privacy || !r->rsn || r->wpa)return 0;
    }
    struct provider *p=vacant(ops);
    if(!p)return 0;
    for(unsigned i=0;i<count;i++){
        const struct wifi_observation *r=&rows[i];
        struct mt76_discovery_row *a=&p->snapshot.row[i].advertisement;
        a->channel=r->channel;a->observations=r->observations;
        a->privacy=a->rsn=true;a->ssid_size=r->size;
        if(r->scan_dbm<0 && r->scan_dbm>=-127)p->scan_dbm[i]=r->scan_dbm;
        for(unsigned j=0;j<r->size;j++)a->ssid[j]=r->ssid[j];
    }
    p->snapshot.count=count;
    p->snapshot.generation=1;
    p->snapshot.complete=p->controlled=p->personal=true;
    p->ops=*ops;p->id=++serial;
    increment(&counts.published);
    return p->id;
}

/* Management requests are consumed only with the radio parked. They
 * never advance the connection serial or share the passphrase queue. */
void wifi_service_link(uint64_t id,void *ctx,uint64_t generation,unsigned state){
    struct provider *p=find(id);
    if(!p || !p->profiles || p->ops.context!=ctx || p->snapshot.generation!=generation ||
       p->connection_state!=SRV_WIFI_CONNECTED || state>SRV_WIFI_LINK_QUIET)return;
    p->link=state;
}

bool wifi_service_profiles(uint64_t id,void *ctx,uint64_t generation,uint64_t serial,
                           unsigned saved,unsigned offline,bool error){
    struct provider *p=find(id);
    if(!p || !p->personal || p->ops.context!=ctx || p->profiles || p->provisioned ||
       p->commands || !generation || (saved>>p->snapshot.count) || (offline&~saved))return false;
    p->profiles=true;p->saved=saved;p->offline=offline;p->storage_error=error;
    p->snapshot.generation=generation;p->commands=serial;
    return true;
}
bool wifi_service_profile_result(uint64_t id,void *ctx,unsigned saved,bool error){
    struct provider *p=find(id);
    if(!p || !p->profiles || p->ops.context!=ctx || (saved>>p->snapshot.count) ||
       (p->offline&~saved))return false;
    p->saved=saved;p->storage_error=error;
    return true;
}
bool wifi_service_take_management(uint64_t id,void *ctx,unsigned *op,unsigned *index){
    struct provider *p=find(id);
    if(!p || !op || !index || p->ops.context!=ctx || !p->manage || p->processing)return false;
    *op=p->manage;*index=p->manage_index;
    p->processing=true;
    return true;
}
bool wifi_service_remember(uint64_t id,void *ctx){
    struct provider *p=find(id);
    return p && p->profiles && p->ops.context==ctx && p->processing && p->remember &&
        p->command.operation==SRV_WIFI_CONNECT;
}
bool wifi_service_provision(uint64_t id,void *context,unsigned index){
    struct provider *p=find(id);
    if(!p || p->ops.context!=context || !p->personal || p->profiles || p->commands ||
       p->provisioned || index>=p->snapshot.count)return false;
    p->provisioned=index+1;
    return true;
}
uint64_t wifi_service_publish_fixed(const struct wifi_service_provider *ops,uint64_t generation,
        unsigned channel,const uint8_t *ssid,unsigned size,unsigned observations){
    if(!ops || !ops->context || !ops->label || !*ops->label || !ops->present ||
       !generation || !observations || (!channel || (channel>14 && channel!=161)) || !ssid || !size || size>32 ||
       !ops->present(ops->context))return 0;
    char name[sizeof ((struct srv_wifi_row *)0)->name];
    if(!mt76_selection_name(ssid,size,name,sizeof name))return 0;
    struct provider *available=vacant(ops);
    if(!available)return 0;
    struct mt76_scan_row *row=&available->snapshot.row[0];
    row->advertisement=(struct mt76_discovery_row){.channel=channel,.privacy=true,.rsn=true,
        .ssid_size=size,.observations=observations};
    for(unsigned i=0;i<size;i++)row->advertisement.ssid[i]=ssid[i];
    available->snapshot.generation=generation;
    available->snapshot.count=1;
    available->snapshot.complete=true;
    available->controlled=true;
    available->ops=*ops;
    available->id=++serial;
    increment(&counts.published);
    return available->id;
}
uint64_t wifi_service_publish_connection(const struct wifi_service_provider *ops,const struct mt76_peer5 *peer,bool *connect_requested){
    if(!peer || !peer->complete || peer->peer.channel!=161)return 0;
    uint64_t id=wifi_service_publish_fixed(ops,peer->generation,161,peer->peer.ssid,peer->peer.ssid_size,peer->observations);
    if(id && connect_requested){
        *connect_requested=false;
        find(id)->connect_requested=connect_requested;
    }
    return id;
}
uint64_t wifi_service_publish(const struct wifi_service_provider *ops,
    const struct mt76_scan_batch *b,const struct mt76_selection_io *io){
    if(!ops || !ops->context || !ops->label || !*ops->label || !ops->present ||
       !io || io->context!=ops->context || !ops->present(ops->context))return 0;
    struct provider *p=vacant(ops);
    if(!p)return 0;
    uint64_t id=++serial;
    if(!mt76_selection_publish(&p->snapshot,b,io) || !ops->present(ops->context)){
        scrub(p,sizeof *p);return 0;
    }
    p->ops=*ops;p->id=id;increment(&counts.published);return id;
}
bool wifi_service_refresh(uint64_t id,const struct mt76_scan_batch *b,const struct mt76_selection_io *io){
    prune();struct provider *p=find(id);if(!p)return false;
    if(p->scanning || p->controlled || p->catalog_count)return false;
    p->selected=false;scrub(&p->choice,sizeof p->choice);
    if(!io || io->context!=p->ops.context){mt76_selection_invalidate(&p->snapshot);return false;}
    bool ok=mt76_selection_publish(&p->snapshot,b,io);
    if(!p->ops.present(p->ops.context)){scrub(p,sizeof *p);return false;}
    return ok;
}
void wifi_service_remove(uint64_t id){struct provider *p=find(id);if(p){increment(&counts.removed);scrub(p,sizeof *p);}}
static uint64_t generation(const struct provider *p){
    return p->catalog_count?1:p->snapshot.generation;
}
static int read_snapshot(uint64_t id,unsigned offset,bool catalog,struct srv_wifi_snapshot *out){
    if(!out)return SRV_WIFI_INVALID;
    increment(&counts.reads);
    *out=(struct srv_wifi_snapshot){.version=SRV_WIFI_VERSION,.size=sizeof *out,.selected=SRV_WIFI_NONE};
    if(catalog && (!id || offset%SRV_WIFI_ROWS))return SRV_WIFI_INVALID;
    prune();struct provider *p=NULL;
    for(unsigned i=0;i<SRV_WIFI_ADAPTERS;i++)if(providers[i].id){
        out->adapter_count++;
        if(!p && (!id || providers[i].id==id))p=&providers[i];
    }
    if(!p)return id?SRV_WIFI_STALE:SRV_WIFI_OK;
    if(catalog && !p->catalog_count)return SRV_WIFI_UNAVAILABLE;
    if(catalog && offset>=p->catalog_count)return SRV_WIFI_INVALID;
    out->owner=p->id;out->generation=generation(p);
    bool after=false;
    for(unsigned i=0;i<SRV_WIFI_ADAPTERS;i++){
        if(after && providers[i].id){out->next_owner=providers[i].id;break;}
        if(&providers[i]==p)after=true;
    }
    for(unsigned i=0;i<sizeof out->adapter-1 && p->ops.label[i];i++){
        unsigned char c=p->ops.label[i];out->adapter[i]=(c>=32 && c<=126)?(char)c:'?';
    }
    if(p->scanning){
        out->flags=SRV_WIFI_SCANNING;
        return SRV_WIFI_OK;
    }
    if(p->catalog_count){
        out->count=p->catalog_count-offset;
        if(out->count>SRV_WIFI_ROWS)out->count=SRV_WIFI_ROWS;
    }else{
        if(!p->snapshot.complete)return SRV_WIFI_OK;
        out->count=p->snapshot.count;
    }
    out->flags=SRV_WIFI_READY;
    if(p->controlled)out->flags|=SRV_WIFI_CONTROL|p->connection_state;
    if(p->personal)out->flags|=SRV_WIFI_PERSONAL;
    if(p->profiles)out->flags|=SRV_WIFI_PROFILES;
    if(p->storage_error)out->flags|=SRV_WIFI_STORAGE_ERROR;
    if(p->manage)out->flags|=SRV_WIFI_REFRESH_PENDING;
    if(p->selected || (p->personal && p->command.operation==SRV_WIFI_CONNECT))out->selected=p->choice.index;
    for(unsigned i=0;i<out->count;i++){
        struct srv_wifi_row *r=&out->row[i];
        const uint8_t *ssid;
        unsigned size;
        bool hidden,conflict,privacy,rsn,wpa;
        r->index=offset+i;
        if(p->catalog_count){
            const struct wifi_observation *a=&p->catalog[r->index];
            r->channel=a->channel;r->observations=a->observations;
            r->scan_dbm=a->scan_dbm<0 && a->scan_dbm>=-127?a->scan_dbm:0;
            ssid=a->ssid;size=a->size;hidden=a->hidden;conflict=a->conflict;
            privacy=a->privacy;rsn=a->rsn;wpa=a->wpa;
        }else{
            const struct mt76_scan_row *v=&p->snapshot.row[i];
            const struct mt76_discovery_row *a=&v->advertisement;
            r->channel=a->channel;r->observations=a->observations;
            r->scan_dbm=p->scan_dbm[i];
            if(p->connection_state==SRV_WIFI_CONNECTED && out->selected==i)r->link=p->link;
            ssid=a->ssid;size=a->ssid_size;hidden=a->hidden;
            conflict=v->channel_conflict || a->ssid_conflict || a->security_conflict;
            privacy=a->privacy;rsn=a->rsn;wpa=a->wpa;
        }
        r->flags=(hidden?SRV_WIFI_ROW_HIDDEN:0)|(conflict?SRV_WIFI_ROW_CONFLICT:0)|
            (privacy?SRV_WIFI_ROW_PRIVACY:0)|(rsn?SRV_WIFI_ROW_RSN:0)|(wpa?SRV_WIFI_ROW_WPA:0)|
            (!p->catalog_count && !hidden && !conflict?SRV_WIFI_ROW_SELECTABLE:0);
        if(p->profiles && (p->saved&(1u<<i)))r->flags|=SRV_WIFI_ROW_SAVED;
        if(p->profiles && (p->offline&(1u<<i))){
            r->flags=(r->flags&~SRV_WIFI_ROW_SELECTABLE)|SRV_WIFI_ROW_OFFLINE;
            r->channel=0;r->observations=0;r->scan_dbm=0;r->link=0;
        }
        if(p->personal && p->provisioned==i+1)r->flags|=SRV_WIFI_ROW_PROVISIONED;
        if(!mt76_selection_name(ssid,size,r->name,sizeof r->name)){
            *out=(struct srv_wifi_snapshot){.version=SRV_WIFI_VERSION,.size=sizeof *out,.selected=SRV_WIFI_NONE};return SRV_WIFI_INVALID;
        }
    }
    return SRV_WIFI_OK;
}
int wifi_service_snapshot(uint64_t id,struct srv_wifi_snapshot *out){
    return read_snapshot(id,0,false,out);
}
int wifi_service_observation_page(uint64_t id,unsigned offset,struct srv_wifi_snapshot *out){
    return read_snapshot(id,offset,true,out);
}
int wifi_service_select(const struct srv_wifi_select *request){
    if(!request || request->version!=SRV_WIFI_VERSION || request->size!=sizeof *request || request->reserved || !request->owner){increment(&counts.refused);return SRV_WIFI_INVALID;}
    prune();struct provider *p=find(request->owner);if(!p){increment(&counts.stale);return SRV_WIFI_STALE;}
    if(p->scanning || p->controlled || p->catalog_count)return SRV_WIFI_UNAVAILABLE;
    struct mt76_selection_choice choice={0};
    enum mt76_selection_status status=mt76_selection_choose(&p->snapshot,request->generation,request->index,&choice);
    int result=SRV_WIFI_INVALID;
    switch(status){
    case MT76_SELECTION_OK:p->choice=choice;p->selected=true;result=SRV_WIFI_OK;break;
    case MT76_SELECTION_STALE:result=SRV_WIFI_STALE;break;
    case MT76_SELECTION_UNAVAILABLE:result=SRV_WIFI_UNAVAILABLE;break;
    case MT76_SELECTION_HIDDEN:result=SRV_WIFI_HIDDEN;break;
    case MT76_SELECTION_CONFLICT:result=SRV_WIFI_CONFLICT;break;
    default:break;
    }
    if(result==SRV_WIFI_OK)increment(&counts.selected);
    else if(result==SRV_WIFI_STALE)increment(&counts.stale);
    else increment(&counts.refused);
    scrub(&choice,sizeof choice);return result;
}

static int request_connection(unsigned operation,const struct srv_wifi_select *r,const struct srv_wifi_join *join,bool remember){
    if(!r || r->version!=SRV_WIFI_VERSION || r->size!=sizeof *r || r->reserved || !r->owner ||
       (operation!=SRV_WIFI_CONNECT && operation!=SRV_WIFI_DISCONNECT &&
        operation!=SRV_WIFI_RESCAN && operation!=SRV_WIFI_FORGET))return SRV_WIFI_INVALID;
    prune();
    struct provider *p=find(r->owner);
    if(!p || !r->generation || generation(p)!=r->generation)return SRV_WIFI_STALE;
    if(!p->controlled || p->connection_state==SRV_WIFI_FAILED || p->connection_state==SRV_WIFI_CLOSED ||
       p->commands==UINT64_MAX)return SRV_WIFI_UNAVAILABLE;
    if(p->command.serial || p->manage)return SRV_WIFI_BUSY;
    if(operation==SRV_WIFI_RESCAN || operation==SRV_WIFI_FORGET){
        if(!p->profiles || (p->connection_state && p->connection_state!=SRV_WIFI_DISCONNECTED))
            return SRV_WIFI_UNAVAILABLE;
        if(operation==SRV_WIFI_RESCAN?r->index!=SRV_WIFI_NONE:
           (r->index>=p->snapshot.count || !(p->saved&(1u<<r->index))))return SRV_WIFI_INVALID;
        p->manage=operation;p->manage_index=r->index;
        return SRV_WIFI_OK;
    }
    if(operation==SRV_WIFI_CONNECT){
        if(r->index>=p->snapshot.count || (p->offline&(1u<<r->index)) ||
           (remember && !p->profiles))return SRV_WIFI_INVALID;
        bool saved=p->profiles && (p->saved&(1u<<r->index));
        if((p->provisioned?(join || p->provisioned!=r->index+1):p->personal!=((join!=NULL)||saved)) ||
           (p->connection_state && p->connection_state!=SRV_WIFI_DISCONNECTED))return SRV_WIFI_INVALID;
        p->remember=remember;
        if(join)p->join=*join;
        else if(saved)p->join=(struct srv_wifi_join){.select=*r};
        p->choice.index=r->index;
        p->connection_state=SRV_WIFI_CONNECTING;
    }else {
        if(r->index!=SRV_WIFI_NONE || p->connection_state!=SRV_WIFI_CONNECTED)return SRV_WIFI_INVALID;
        p->connection_state=SRV_WIFI_DISCONNECTING;
    }
    if(p->connect_requested)*p->connect_requested=operation==SRV_WIFI_CONNECT;
    p->command=(struct wifi_service_command){.serial=++p->commands,.operation=operation};
    return SRV_WIFI_OK;
}

int wifi_service_request(unsigned operation,const struct srv_wifi_select *r){
    return request_connection(operation,r,NULL,false);
}

static int join_psk(const struct srv_wifi_join *join,bool remember){
    if(!join || join->length<8 || join->length>sizeof join->pass)return SRV_WIFI_INVALID;
    for(unsigned i=0;i<sizeof join->pass;i++){
        unsigned c=join->pass[i];
        if(i<join->length?(c<32 || c>126):c!=0)return SRV_WIFI_INVALID;
    }
    return request_connection(SRV_WIFI_CONNECT,&join->select,join,remember);
}
int wifi_service_join(const struct srv_wifi_join *join){
    return join_psk(join,false);
}
int wifi_service_join_save(const struct srv_wifi_join *join){
    return join_psk(join,true);
}

bool wifi_service_take_join(uint64_t id,void *context,struct wifi_service_command *out,struct srv_wifi_join *join){
    if(!join)return false;
    scrub(join,sizeof *join);
    prune();
    struct provider *p=find(id);
    if(!p || !out || !p->personal || p->ops.context!=context || !p->join.select.owner ||
       !p->command.serial || p->command.operation!=SRV_WIFI_CONNECT || p->processing)return false;
    *join=p->join;
    scrub(&p->join,sizeof p->join);
    *out=p->command;
    p->processing=true;
    return true;
}

bool wifi_service_take(uint64_t id,void *context,struct wifi_service_command *out){
    prune();
    struct provider *p=find(id);
    if(!p || !out || p->ops.context!=context || !p->command.serial || p->processing || p->join.select.owner)return false;
    *out=p->command;
    p->processing=true;
    return true;
}

bool wifi_service_finish(uint64_t id,void *context,const struct wifi_service_command *command,bool success){
    prune();
    struct provider *p=find(id);
    if(!p || p->ops.context!=context || !command || !p->processing ||
       p->command.serial!=command->serial || p->command.operation!=command->operation)return false;
    p->selected=success && command->operation==SRV_WIFI_CONNECT;
    p->connection_state=success?(p->selected?SRV_WIFI_CONNECTED:0):SRV_WIFI_FAILED;
    p->failed_connect=!success && command->operation==SRV_WIFI_CONNECT?command->serial:0;
    p->processing=false;
    p->command=(struct wifi_service_command){0};
    return true;
}
bool wifi_service_rearm_connection(uint64_t id,void *context,const struct wifi_service_command *command,uint64_t next){
    prune();
    struct provider *p=find(id);
    if(!p || !p->controlled || p->ops.context!=context ||
       p->connection_state!=SRV_WIFI_DISCONNECTING || !command ||
       command->operation!=SRV_WIFI_DISCONNECT || p->snapshot.generation==UINT64_MAX ||
       next!=p->snapshot.generation+1 || !wifi_service_finish(id,context,command,true))return false;
    p->snapshot.generation=next;
    p->connection_state=SRV_WIFI_DISCONNECTED;
    return true;
}
bool wifi_service_retry_connection(uint64_t id,void *context,const struct wifi_service_command *command,uint64_t next){
    prune();
    struct provider *p=find(id);
    if(!p || !p->controlled || p->ops.context!=context || p->connection_state!=SRV_WIFI_FAILED ||
       p->processing || p->command.serial || !command || command->operation!=SRV_WIFI_CONNECT ||
       !command->serial || p->failed_connect!=command->serial || p->snapshot.generation==UINT64_MAX ||
       next!=p->snapshot.generation+1)return false;
    p->snapshot.generation=next;
    p->connection_state=SRV_WIFI_DISCONNECTED;
    p->failed_connect=0;
    return true;
}
void wifi_service_seal_connection(uint64_t id,void *context,bool success){
    struct provider *p=find(id);
    if(!p || !p->controlled || p->ops.context!=context)return;
    p->selected=false;
    scrub(&p->join,sizeof p->join);
    p->connection_state=success?SRV_WIFI_CLOSED:SRV_WIFI_FAILED;
    p->failed_connect=0;
    p->processing=false;
    p->command=(struct wifi_service_command){0};
}

/* A completed empty or unselectable list is valid UI data. Keep the older
 * populated-only trial policy unless the explicit new profile opts in. */
bool wifi_service_trial_ready(int status,const struct srv_wifi_snapshot *s,bool allow_empty){
    if(status!=SRV_WIFI_OK || !s || s->version!=SRV_WIFI_VERSION || s->size!=sizeof *s ||
       !s->owner || !s->generation || !s->adapter_count || s->adapter_count>SRV_WIFI_ADAPTERS ||
       s->flags!=SRV_WIFI_READY || s->count>SRV_WIFI_ROWS ||
       (s->selected!=SRV_WIFI_NONE && s->selected>=s->count))return false;
    bool selectable=false;
    for(unsigned i=0;i<s->count;i++)if(s->row[i].flags&SRV_WIFI_ROW_SELECTABLE)selectable=true;
    return allow_empty || selectable;
}
