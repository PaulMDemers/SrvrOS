/* A restore stages its verified payload privately before publishing a plan.
 * Each move is exclusive and recoverable from the file's current location. */
#define RESTORE_HISTORY "portable-profile.restore"
#define RESTORE_LIMIT 99999999u
#define RESTORE_SETTINGS ".config/srvros/portable.json"

struct restore_history {
    char root[PATH_CAP];
    char entry[PATH_CAP];
    unsigned last;
};

static cJSON *restore_binding(void) {
    cJSON *binding=object();
    addstr(binding,"alias",account_import.alias);
    addnum(binding,"uid",account_import.uid);
    addnum(binding,"gid",account_import.gid);
    return binding;
}

static void restore_private_directory(const char *path) {
    struct stat st;
    require(!lstat(path,&st) && S_ISDIR(st.st_mode) && st.st_uid==account_import.uid &&
        !(st.st_mode&0077),"restore history must be private");
}

static int restore_lock(void) {
    char root[PATH_CAP],path[PATH_CAP];
    require(account_export_has_import(),"restore requires a completed profile import");
    path_join(root,getenv("HOME"),RESTORE_HISTORY);
    ensure_dir(root);
    restore_private_directory(root);
    path_join(path,root,"lock");
    int fd=open(path,O_RDWR|O_CREAT|O_NOFOLLOW,0600);
    struct stat st;
    require(fd>=0 && !fstat(fd,&st) && S_ISREG(st.st_mode) && st.st_nlink==1 &&
        st.st_uid==account_import.uid && !(st.st_mode&0077),"cannot open private restore lock");
    struct flock lock={.l_type=F_WRLCK,.l_whence=SEEK_SET};
    require(!fcntl(fd,F_SETLK,&lock),"another profile restore or rollback is running");
    return fd;
}

static bool restore_has(const char *entry,const char *name) {
    char path[PATH_CAP];
    path_join(path,entry,name);
    return exists(path);
}

static unsigned restore_number(const char *name) {
    if(strlen(name)!=8)return 0;
    unsigned number=0;
    for(unsigned i=0;i<8;i++) {
        if(name[i]<'0'||name[i]>'9')return 0;
        number=number*10+(unsigned)(name[i]-'0');
    }
    return number;
}

static struct restore_history restore_history_open(void) {
    struct restore_history history={0};
    path_join(history.root,getenv("HOME"),RESTORE_HISTORY);
    if(!exists(history.root))return history;
    restore_private_directory(history.root);
    DIR *dir=opendir(history.root);
    require(dir!=NULL,"cannot read restore history");
    unsigned latest=0;
    struct dirent *item;
    while((item=read_entry(dir))) {
        unsigned number=restore_number(item->d_name);
        if(!number)continue;
        if(number>history.last)history.last=number;
        char entry[PATH_CAP];path_join(entry,history.root,item->d_name);
        restore_private_directory(entry);
        if(number>latest && restore_has(entry,"plan.json") && !restore_has(entry,"rolled-back")) {
            latest=number;
            strcpy(history.entry,entry);
        }
    }
    require(!closedir(dir),"cannot close restore history");
    return history;
}

static bool restore_pending(const struct restore_history *history) {
    return history->entry[0] &&
        (!restore_has(history->entry,"done") || restore_has(history->entry,"undo.json"));
}

static bool restore_folded_conflict(const char *a,const char *b) {
    while(*a && *b && lower_ascii(*a)==lower_ascii(*b)){a++;b++;}
    return (!*a && (!*b||*b=='/')) || (!*b && *a=='/');
}

/* Resolve the existing spelling at each level on case-insensitive volumes. */
static bool restore_lookup(const char *parent,char name[65],bool *directory) {
    if(!exists(parent))return false;
    parents(parent);
    struct stat st;
    require(!lstat(parent,&st) && S_ISDIR(st.st_mode),"restore document parent is not a directory");
    DIR *dir=opendir(parent);
    require(dir!=NULL,"cannot inspect document names");
    struct dirent *entry;
    bool found=false;
    while((entry=read_entry(dir))) {
        const char *a=entry->d_name,*b=name;
        while(*a && *b && lower_ascii(*a)==lower_ascii(*b)){a++;b++;}
        if(*a||*b)continue;
        require(!found,"ambiguous document names differing only in case");
        strcpy(name,entry->d_name);
        found=true;
    }
    require(!closedir(dir),"cannot close document directory");
    if(found && directory) {
        char path[PATH_CAP];path_join(path,parent,name);
        require(!lstat(path,&st),"document path changed during review");
        *directory=S_ISDIR(st.st_mode);
    }
    return found;
}

static bool restore_conflict(const struct bundle *bundle,const char *candidate,
                             char targets[MAX_FILES][PATH_CAP],unsigned index,bool renamed) {
    for(unsigned i=0;i<index;i++)
        if(restore_folded_conflict(candidate,targets[i]))return true;
    if(renamed)for(unsigned i=index+1;i<bundle->count;i++)
        if(restore_folded_conflict(candidate,bundle->paths[i]))return true;
    char parent[PATH_CAP],name[65];path_join(parent,account_import.destination,candidate);
    char *slash=strrchr(parent,'/');
    strcpy(name,slash+1);*slash=0;
    return restore_lookup(parent,name,NULL);
}

static bool restore_destination(const struct bundle *bundle,char targets[MAX_FILES][PATH_CAP],unsigned index) {
    const char *part=bundle->paths[index]+sizeof("Documents/")-1;
    char relative[PATH_CAP]="Documents";
    bool blocked=false;
    for(const char *slash;(slash=strchr(part,'/'));part=slash+1) {
        char parent[PATH_CAP],name[65];
        size_t length=(size_t)(slash-part);
        memcpy(name,part,length);name[length]=0;
        path_join(parent,account_import.destination,relative);
        bool directory=false;
        if(restore_lookup(parent,name,&directory) && !directory)blocked=true;
        char next[PATH_CAP];path_join(next,relative,name);
        for(unsigned i=0;i<index;i++)
            if(restore_folded_conflict(next,targets[i]) && strlen(targets[i])<=strlen(next))blocked=true;
        if(blocked){strcpy(relative,"Documents");break;}
        strcpy(relative,next);
    }
    const char *leaf=strrchr(bundle->paths[index],'/')+1;
    if(!blocked) {
        path_join(targets[index],relative,leaf);
        if(!restore_conflict(bundle,targets[index],targets,index,false))return false;
    }
    const char *extension=strrchr(leaf,'.');
    if(!extension || strlen(extension)>20)extension=leaf+strlen(leaf);
    size_t stem=(size_t)(extension-leaf);
    size_t prefix=strlen(account_import.destination)+strlen(relative)+2;
    size_t capacity=prefix<159?159-prefix:0;
    if(capacity>64)capacity=64;
    for(unsigned count=1;count<=4096;count++) {
        char name[65],suffix[40];
        snprintf(suffix,sizeof(suffix)," - restored %u%s",count,extension);
        require(capacity>strlen(suffix),"document path leaves too little room for a restored copy");
        size_t keep=capacity-strlen(suffix);
        if(stem<keep)keep=stem;
        snprintf(name,sizeof(name),"%.*s%s",(int)keep,leaf,suffix);
        path_join(targets[index],relative,name);
        if(!restore_conflict(bundle,targets[index],targets,index,true))return true;
    }
    fail("could not choose a free name for the restored copy");
    return false;
}

static void restore_hash(const char *path,char hash[65],struct profile_stream_info *info) {
    parents(path);
    profile_stream_handle fd=profile_stream_open_read(path);
    require(fd>=0 && !profile_stream_stat(fd,info) && stream_info_regular(info) &&
        info->size<=PROFILE_STREAM_META+PROFILE_STREAM_FILE &&
        !profile_stream_hash(fd,0,info->size,hash) && !profile_stream_close(fd),"cannot verify restore file");
}

static void restore_move(const char *source,const char *destination,const char *expected) {
    struct profile_stream_info info;char actual[65],parent[PATH_CAP];
    restore_hash(source,actual,&info);
    require(!expected || !strcmp(expected,actual),"file changed since restore review");
    parents(destination);
    require(!exists(destination) && !profile_stream_publish(source,destination,&info),"restore file is busy or destination already exists");
    strcpy(parent,source);*strrchr(parent,'/')=0;flush_dir(parent);
    strcpy(parent,destination);*strrchr(parent,'/')=0;flush_dir(parent);
    verify_stream_file(destination,info.size,actual,&info);
}

static void restore_mark(const char *entry,const char *name) {
    char path[PATH_CAP];path_join(path,entry,name);
    ensure_dir(path);flush_dir(entry);
}

static void restore_doc_paths(const char *entry,const char *relative,unsigned i,char live[PATH_CAP],char saved[PATH_CAP]) {
    char name[16];snprintf(name,sizeof(name),"doc-%02u",i);
    path_join(live,account_import.destination,relative);
    path_join(saved,entry,name);
}

static bool restore_digest(const char *hash) {
    if(strlen(hash)!=64)return false;
    return strspn(hash,"0123456789abcdef")==64;
}

static cJSON *restore_read_plan(const char *entry) {
    char path[PATH_CAP],id[37];path_join(path,entry,"plan.json");
    cJSON *plan=read_json(path,PROFILE_STREAM_META);
    const char *keys[]={"version","profile_id","before","after","documents"};
    fields(plan,keys,5);
    marker_read(account_import.destination,id);
    require(number(get(plan,"version"),1)==1 && !strcmp(id,str(get(plan,"profile_id"))) &&
        restore_digest(str(get(plan,"before"))) && restore_digest(str(get(plan,"after"))),"restore plan does not match this profile");
    cJSON *docs=get(plan,"documents");
    require(cJSON_IsArray(docs) && cJSON_GetArraySize(docs)<=MAX_FILES,"invalid restore documents");
    uint64_t total=0;
    for(cJSON *doc=docs->child;doc;doc=doc->next) {
        const char *keys[]={"path","size","sha256"};
        fields(doc,keys,3);
        const char *path=str(get(doc,"path"));document_path(path);
        for(cJSON *earlier=docs->child;earlier!=doc;earlier=earlier->next)
            collision(path,str(get(earlier,"path")));
        total+=number(get(doc,"size"),PROFILE_STREAM_FILE);
        require(total<=PROFILE_STREAM_TOTAL,"restore document total exceeds the bundle limit");
        require(restore_digest(str(get(doc,"sha256"))),"invalid restore document digest");
    }
    return plan;
}

static void restore_apply(const char *entry,cJSON *plan) {
    const char *before=str(get(plan,"before")),*after=str(get(plan,"after"));
    unsigned i=0;
    for(cJSON *doc=get(plan,"documents")->child;doc;doc=doc->next,i++) {
        char live[PATH_CAP],saved[PATH_CAP];
        restore_doc_paths(entry,str(get(doc,"path")),i,live,saved);
        const char *digest=str(get(doc,"sha256"));
        if(exists(saved)) {
            for(char *p=live+strlen(account_import.destination)+1;*p;p++)if(*p=='/') {
                *p=0;ensure_dir(live);*p='/';
            }
            restore_move(saved,live,digest);
        } else verify_stream_file(live,number(get(doc,"size"),PROFILE_STREAM_FILE),digest,NULL);
        checkpoint("restore-document");
    }
    if(strcmp(before,after)) {
        char live[PATH_CAP],old[PATH_CAP],next[PATH_CAP];
        path_join(live,account_import.destination,RESTORE_SETTINGS);
        path_join(old,entry,"before.json");path_join(next,entry,"after.json");
        if(!exists(old))restore_move(live,old,before);
        struct profile_stream_info info;char hash[65];
        restore_hash(old,hash,&info);
        require(!strcmp(hash,before),"previous settings changed during restore");
        checkpoint("restore-settings-saved");
        if(exists(next))restore_move(next,live,after);
        else {restore_hash(live,hash,&info);require(!strcmp(hash,after),"restored settings changed before completion");}
    }
    restore_mark(entry,"done");
    puts("profile: restored; previous version available");
}

static void restore_publish_json(const char *entry,const char *temporary,const char *name,const char *contents) {
    char draft[PATH_CAP],final[PATH_CAP];
    path_join(draft,entry,temporary);path_join(final,entry,name);
    if(exists(draft))require(!unlink(draft),"cannot clear interrupted restore draft");
    write_new(draft,contents,strlen(contents));
    char hash[65];profile_sha256(contents,strlen(contents),hash);
    restore_move(draft,final,hash);
}

static void restore_stage(struct restore_history *history,struct bundle *bundle,cJSON *plan,const char *settings) {
    require(history->last<RESTORE_LIMIT,"restore history is full");
    char name[16];snprintf(name,sizeof(name),"%08u",history->last+1);
    path_join(history->entry,history->root,name);
    require(!mkdir(history->entry,0700),"cannot allocate restore history");
    flush_dir(history->root);
    unsigned i=0;
    for(cJSON *doc=get(plan,"documents")->child;doc;doc=doc->next,i++) {
        char live[PATH_CAP],saved[PATH_CAP],hash[65];
        restore_doc_paths(history->entry,str(get(doc,"path")),i,live,saved);
        profile_stream_handle fd=profile_stream_open_new(saved);
        require(fd>=0 && !profile_stream_copy(bundle->fd,bundle->offsets[i],bundle->sizes[i],fd,hash,-1) &&
            !strcmp(hash,bundle->hashes[i]) && !profile_stream_sync(fd) && !profile_stream_close(fd),"cannot stage restored document");
        verify_stream_file(saved,bundle->sizes[i],hash,NULL);
    }
    if(settings) {
        char path[PATH_CAP];path_join(path,history->entry,"after.json");
        write_new(path,settings,strlen(settings));
    }
    stream_full_check(bundle);
    flush_dir(history->entry);
    restore_publish_json(history->entry,"draft","plan.json",json_text(plan));
    checkpoint("restore-staged");
    restore_apply(history->entry,plan);
}

static void restore_diff(cJSON *from,cJSON *to,cJSON *previous,cJSON *changes) {
    for(cJSON *value=to->child;value;value=value->next) {
        unsigned before=number(get(from,value->string),UINT32_MAX);
        unsigned after=number(value,UINT32_MAX);
        if(before==after)continue;
        addnum(previous,value->string,before);
        addnum(changes,value->string,after);
    }
}

static void restore_review_hash(cJSON *out,const char *binding,char hash[65]) {
    struct profile_sha256_ctx digest;profile_sha256_init(&digest);
    profile_sha256_update(&digest,binding,strlen(binding));
    char *text=json_text(out);profile_sha256_update(&digest,text,strlen(text));free(text);
    profile_sha256_final(&digest,hash);
}

/* The desktop applies cursor and wallpaper-cycle fields as groups. Carry
 * forward the other effective values when a bundle only supplies part of one. */
static void restore_merge_preferences(cJSON *merged,cJSON *incoming,cJSON *original) {
    static const char *const groups[][4]={
        {"cursor_icon","cursor_scale"},
        {"wallpaper_mode","slideshow_mask","slideshow_minutes","daylight_wallpaper"},
    };
    for(unsigned g=0;g<sizeof(groups)/sizeof(*groups);g++) {
        bool selected=false;
        for(unsigned i=0;i<4 && groups[g][i];i++)
            if(cJSON_GetObjectItemCaseSensitive(incoming,groups[g][i]))selected=true;
        if(!selected)continue;
        for(unsigned i=0;i<4 && groups[g][i];i++) {
            const char *key=groups[g][i];
            if(!cJSON_GetObjectItemCaseSensitive(merged,key))
                addnum(merged,key,number(get(original,key),UINT32_MAX));
        }
    }
    for(cJSON *item=incoming->child;item;item=item->next) {
        cJSON_DeleteItemFromObjectCaseSensitive(merged,item->string);
        addnum(merged,item->string,number(item,UINT32_MAX));
    }
}

static void review_restore(struct bundle *source,const char *selection,const char *expected) {
    int lock=expected?restore_lock():-1;
    struct restore_history history=restore_history_open();
    require(!restore_pending(&history),"finish the pending operation in Profiles Recover");
    char selected[65];select_account_items(source,selection,selected);
    cJSON *plan=object(),*documents=cJSON_CreateArray();
    char id[37];marker_read(account_import.destination,id);
    addnum(plan,"version",1);addstr(plan,"profile_id",id);
    char path[PATH_CAP];path_join(path,account_import.destination,RESTORE_SETTINGS);
    size_t length;unsigned char *old=read_file(path,4096,&length);
    char before[65],after[65];profile_sha256(old,length,before);
    cJSON *merged=parse(old,length);
    cJSON *original=complete_preferences(account_saved_preferences(getenv("HOME"),old,length));
    restore_merge_preferences(merged,get(source->json,"preferences"),original);
    preferences(merged);
    char *settings=json_text(merged);
    cJSON *updated=complete_preferences(account_saved_preferences(getenv("HOME"),settings,strlen(settings)));
    cJSON *previous=object(),*changes=object();
    restore_diff(original,updated,previous,changes);
    if(cJSON_GetArraySize(changes))profile_sha256(settings,strlen(settings),after);
    else {strcpy(after,before);settings=NULL;}
    addstr(plan,"before",before);addstr(plan,"after",after);attach(plan,"documents",documents);

    cJSON *out=review_data("import",selected,source,account_import.destination,restore_binding());
    require(cJSON_AddBoolToObject(out,"restore",1)!=NULL,"out of memory");
    require(cJSON_ReplaceItemInObjectCaseSensitive(out,"preferences",changes),"cannot report restore settings");
    attach(out,"previous_preferences",previous);
    char targets[MAX_FILES][PATH_CAP];
    cJSON *row=get(out,"documents")->child;
    for(unsigned i=0;i<source->count;i++,row=row->next) {
        bool renamed=restore_destination(source,targets,i);
        char full[PATH_CAP];path_join(full,account_import.destination,targets[i]);
        const char *slash=strrchr(full,'/');
        require((size_t)(slash-full)+40<160,"document parent leaves insufficient save space");
        cJSON *doc=object();addstr(doc,"path",targets[i]);addnum(doc,"size",(unsigned)source->sizes[i]);
        addstr(doc,"sha256",source->hashes[i]);
        require(cJSON_AddItemToArray(documents,doc),"out of memory");
        cJSON_DeleteItemFromObjectCaseSensitive(row,"path");addstr(row,"path",targets[i]);
        if(renamed)require(cJSON_AddBoolToObject(row,"kept_both",1)!=NULL,"out of memory");
    }
    char reviewed[65];restore_review_hash(out,json_text(plan),reviewed);
    cJSON_DeleteItemFromObjectCaseSensitive(out,"sha256");addstr(out,"sha256",reviewed);
    if(expected) {
        require(!strcmp(reviewed,expected),"bundle, settings, or destination changed since review");
        if(settings || source->count)restore_stage(&history,source,plan,settings);
        else puts("profile: already current");
        require(!close(lock),"cannot close restore lock");
    } else puts(json_text(out));
}

static bool rollback_copy(const char *live,const char *saved,const char *digest) {
    struct stat st;
    if(exists(saved) || !exists(live) || lstat(live,&st) || !S_ISREG(st.st_mode) ||
       st.st_nlink!=1 || st.st_size<0 || (uint64_t)st.st_size>PROFILE_STREAM_FILE)return false;
    struct profile_stream_info info;char hash[65];restore_hash(live,hash,&info);
    return !strcmp(hash,digest);
}

static void restore_undo(const char *entry,cJSON *plan) {
    char path[PATH_CAP];path_join(path,entry,"undo.json");
    cJSON *undo=read_json(path,4096);
    const char *keys[]={"current"};
    fields(undo,keys,1);
    const char *current=str(get(undo,"current"));
    require(restore_digest(current),"invalid rollback plan");
    unsigned i=0;
    for(cJSON *doc=get(plan,"documents")->child;doc;doc=doc->next,i++) {
        char live[PATH_CAP],saved[PATH_CAP];
        restore_doc_paths(entry,str(get(doc,"path")),i,live,saved);
        const char *digest=str(get(doc,"sha256"));
        if(exists(saved))verify_stream_file(saved,number(get(doc,"size"),PROFILE_STREAM_FILE),digest,NULL);
        else if(rollback_copy(live,saved,digest))restore_move(live,saved,digest);
        checkpoint("rollback-document");
    }
    const char *before=str(get(plan,"before"));
    if(strcmp(before,str(get(plan,"after")))) {
        char old[PATH_CAP],live[PATH_CAP],saved[PATH_CAP];
        path_join(old,entry,"before.json");path_join(live,account_import.destination,RESTORE_SETTINGS);
        path_join(saved,entry,"undo-settings.json");
        if(exists(old)) {
            if(!exists(saved))restore_move(live,saved,current);
            checkpoint("rollback-settings-saved");
            restore_move(old,live,before);
        } else {
            struct profile_stream_info info;char hash[65];restore_hash(live,hash,&info);
            require(exists(saved) && !strcmp(hash,before),"previous settings changed before rollback finished");
        }
    }
    restore_mark(entry,"rolled-back");
    puts("profile: rolled back the restore");
}

static void review_rollback(const char *expected) {
    int lock=expected?restore_lock():-1;
    require(account_export_has_import(),"rollback requires a completed profile import");
    struct restore_history history=restore_history_open();
    require(history.entry[0],"no profile restore is available to roll back");
    require(!restore_pending(&history),"finish the pending operation in Profiles Recover");
    cJSON *plan=restore_read_plan(history.entry);
    char path[PATH_CAP];path_join(path,account_import.destination,RESTORE_SETTINGS);
    size_t length;unsigned char *data=read_file(path,4096,&length);
    char current[65];profile_sha256(data,length,current);
    cJSON *previous=object(),*changes=object();
    const char *before=str(get(plan,"before"));
    if(strcmp(before,str(get(plan,"after")))) {
        path_join(path,history.entry,"before.json");
        size_t old_length;unsigned char *old=read_file(path,4096,&old_length);
        char hash[65];profile_sha256(old,old_length,hash);
        require(!strcmp(hash,before),"retained previous settings changed");
        cJSON *current_prefs=complete_preferences(account_saved_preferences(getenv("HOME"),data,length));
        cJSON *old_prefs=complete_preferences(account_saved_preferences(getenv("HOME"),old,old_length));
        restore_diff(current_prefs,old_prefs,previous,changes);
        free(old);
    }
    free(data);
    struct bundle bundle={0};bundle.json=object();
    attach(bundle.json,"profile",export_identity(account_import.destination));
    attach(bundle.json,"preferences",changes);
    bool moved[MAX_FILES];
    for(cJSON *doc=get(plan,"documents")->child;doc;doc=doc->next) {
        unsigned i=bundle.count++;
        bundle.paths[i]=str(get(doc,"path"));
        bundle.sizes[i]=number(get(doc,"size"),PROFILE_STREAM_FILE);
        bundle.total+=bundle.sizes[i];
        char live[PATH_CAP],saved[PATH_CAP];restore_doc_paths(history.entry,bundle.paths[i],i,live,saved);
        moved[i]=rollback_copy(live,saved,str(get(doc,"sha256")));
    }
    cJSON *out=review_data("rollback",current,&bundle,account_import.destination,restore_binding());
    attach(out,"previous_preferences",previous);
    unsigned i=0;
    for(cJSON *row=get(out,"documents")->child;row;row=row->next,i++)
        require(cJSON_AddBoolToObject(row,"archive",moved[i])!=NULL,"out of memory");
    char reviewed[65];restore_review_hash(out,history.entry,reviewed);
    cJSON_DeleteItemFromObjectCaseSensitive(out,"sha256");addstr(out,"sha256",reviewed);
    if(expected) {
        require(!strcmp(reviewed,expected),"the profile changed since rollback review");
        cJSON *undo=object();addstr(undo,"current",current);
        restore_publish_json(history.entry,"undo-draft","undo.json",json_text(undo));
        checkpoint("rollback-started");
        restore_undo(history.entry,plan);
        require(!close(lock),"cannot close restore lock");
    } else puts(json_text(out));
}

static bool recover_restore(bool check) {
    struct restore_history history=restore_history_open();
    if(!restore_pending(&history))return false;
    int lock=check?-1:restore_lock();
    history=restore_history_open();
    require(restore_pending(&history),"no pending profile restore");
    cJSON *plan=restore_read_plan(history.entry);
    if(check)puts("profile: pending restore or rollback");
    else {
        if(restore_has(history.entry,"undo.json"))restore_undo(history.entry,plan);
        else restore_apply(history.entry,plan);
        require(!close(lock),"cannot close restore lock");
    }
    return true;
}

/* An active rollback generation stays protected. An explicit generation ID
 * selects only an abandoned stage or an already rolled-back archive. */
static void account_history(const char *discard) {
    int lock=restore_lock();
    struct restore_history h=restore_history_open();
    if(discard) {
        require(restore_number(discard),"expected an eight-digit restore generation");
        char entry[PATH_CAP],path[PATH_CAP];path_join(entry,h.root,discard);
        restore_private_directory(entry);
        bool retired=restore_has(entry,"rolled-back");
        require(retired || !restore_has(entry,"plan.json"),"generation still supports rollback or recovery");
        /* Remove the plan first so interruption cannot reactivate this entry. */
        if(retired && restore_has(entry,"plan.json")) {
            path_join(path,entry,"plan.json");
            require(!unlink(path),"cannot discard restore plan");
            flush_dir(entry);
        }
        DIR *dir=opendir(entry);
        require(dir!=NULL,"cannot open restore archive");
        struct dirent *item;
        char names[MAX_FILES+12][65];unsigned count=0;
        while((item=read_entry(dir))) {
            if(!strcmp(item->d_name,".") || !strcmp(item->d_name,".."))continue;
            require(count<MAX_FILES+12 && strlen(item->d_name)<65,"unexpected restore archive contents");
            strcpy(names[count++],item->d_name);
        }
        require(!closedir(dir),"cannot close archive");
        for(unsigned i=0;i<count;i++) {
            struct stat st;path_join(path,entry,names[i]);
            require(!lstat(path,&st) && st.st_uid==account_import.uid,"archive member changed");
            require(S_ISDIR(st.st_mode)?!rmdir(path):S_ISREG(st.st_mode) && !unlink(path),"cannot discard archive member");
        }
        require(!rmdir(entry),"cannot remove archive directory");flush_dir(h.root);
        puts("profile: discarded restore generation");
    } else {
        DIR *dir=opendir(h.root);
        require(dir!=NULL,"cannot list restore history");
        struct dirent *item;
        while((item=read_entry(dir)))if(restore_number(item->d_name)) {
            char entry[PATH_CAP];path_join(entry,h.root,item->d_name);
            restore_private_directory(entry);
            const char *status=restore_has(entry,"rolled-back")?"rolled back":
                !restore_has(entry,"plan.json")?"abandoned stage":
                restore_has(entry,"undo.json") || !restore_has(entry,"done")?"recovery pending":"available for rollback";
            printf("%s  %s\n",item->d_name,status);
        }
        require(!closedir(dir),"cannot close restore history");
    }
    require(!close(lock),"cannot close restore history lock");
}
