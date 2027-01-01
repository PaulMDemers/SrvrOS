#define _XOPEN_SOURCE 700
#include "../userspace/apps/desktools/files_app.c"
#include "../userspace/apps/desktools/picker.c"
#include <assert.h>

void tool_text_search_close(struct tool *t) { (void)t;assert(0); }
void tool_text_request(struct tool *t,int pending) { (void)t;(void)pending;assert(0); }
void tool_text_save_path(struct tool *t,const char *path,struct desk_file_identity identity) { (void)identity; (void)t;(void)path;assert(0); }
void tool_text_open_path(struct tool *t,const char *path,struct desk_file_identity identity) { (void)identity; (void)t;(void)path;assert(0); }
void tool_settings_import_wallpaper(struct tool *t,const char *path,int apply,struct desk_file_identity identity) { (void)identity;(void)t;(void)path;(void)apply;assert(0); }
int desk_file_job_init(struct desk_file_job *job) { (void)job;assert(0);return -1; }
void tool_context_open(struct tool *t,int x,int y,int keyboard) { (void)t;(void)x;(void)y;(void)keyboard;assert(0); }
void tool_files_info_open(struct tool *t) { (void)t;assert(0); }
void tool_files_info_finish(struct tool *t,int result) { (void)t;(void)result;assert(0); }
void tool_files_copy_path(struct tool *t) { (void)t;assert(0); }
static struct tool t;
static int remounted;
long srv_stat(const char *path,struct srv_stat *st) {
    const char *leaf=strrchr(path,'/');
    for(int i=0;leaf && i<t.file_count;i++) if(!strcmp(leaf+1,t.entries[i].name)) {
        const struct desk_file_entry *e=&t.entries[i];
        *st=(struct srv_stat){.device=e->device+remounted,.inode=e->inode,.type=e->directory};
        return 0;
    }
    return -1;
}
static unsigned started,launched,clipboard_id,cancels;
static unsigned bundle_launches,document_requests,drop_requests;
static const char *requested_path="/fat/notes.txt";
int desk_app_drop_selection(struct desk_app *app,const char *path,unsigned serial,struct desk_file_identity identity) {
    assert(identity.device==12 && identity.inode==(drop_requests==2?8:5));
    assert(app==&t.window && (serial&DESK_DROP_SERIAL)==42);
    assert(!strcmp(path,drop_requests==2?"/fat/Alpha":"/fat/notes.txt"));
    assert((serial>>DESK_DROP_SHIFT)==(drop_requests==1));
    drop_requests++;return 0;
}
int desk_app_launch_bundle(struct desk_app *app,const char *path) {
    assert(app==&t.window && !strcmp(path,"/fat/Sketch.app"));bundle_launches++;return 0;
}
int desk_app_open_selection(struct desk_app *app,const char *path,int choose_handler,struct desk_file_identity identity) {
    assert(identity.device==12 && identity.inode);
    assert(app==&t.window && choose_handler && !strcmp(path,requested_path));
    assert(!t.modal);document_requests++;return 0;
}
int desk_app_cancel_close(struct desk_app *app) { (void)app;cancels++;return 0; }
static int refuse_start;
static unsigned expected_app=DESK_APP_TEXT;
static const char *expected_path="/fat/notes.txt";
/* This fixture runs synchronous Files actions on a host without an SD slot. */
static long ticks=10,usb_test[SRV_USB_VOLUMES];
long srv_ticks(void) { return ticks; }
long srv_usb_volume(unsigned index,unsigned generation) {
    assert(index<SRV_USB_VOLUMES);
    if(generation) {
        if(SRV_USB_GENERATION(usb_test[index])!=generation)return -1;
        usb_test[index]=(generation<<8)|SRV_USB_EJECTING;
    }
    return usb_test[index];
}
long srv_sdxc_control(unsigned operation) {
    assert(operation==SRV_SDXC_STATUS);
    return SRV_SDXC_UNAVAILABLE;
}
void srv_puts(const char *s) { (void)s; }
void tool_status(struct tool *p,const char *s) { snprintf(p->status,sizeof(p->status),"%s",s);if(p->prompt_mode) snprintf(p->prompt.dialog.message,sizeof(p->prompt.dialog.message),"%s",s); }
void tool_layout(struct tool *p) {
    tool_files_layout(p);
    if(p->prompt_mode) desk_prompt_configure(&p->prompt,(struct desk_rect){0,0,720,480});
    if(p->modal) desk_dialog_configure(&p->dialog,(struct desk_rect){0,0,720,480});
    desk_ui_layout_changed(&p->ui);
}
int desk_app_launch_file(struct desk_app *window,unsigned application,const char *path,struct desk_file_identity identity) {
    assert(window==&t.window && identity.device==12 && identity.inode);
    tool_launch(&t,application,path);return 0;
}
void tool_launch(struct tool *p,int application,const char *path) { (void)p;assert((unsigned)application==expected_app && !strcmp(path,expected_path));launched++; }
void tool_clipboard_action(struct tool *p,struct desk_action a) { (void)p;clipboard_id=a.id; }
int desk_file_job_start(struct desk_file_job *j,unsigned op,const char *path,const void *data,size_t length,unsigned flags,uint32_t crc) {
    (void)flags;(void)crc;if(j->busy || refuse_start) return -1;
    j->request=(struct desk_file_request){.id=++j->next_id,.operation=op,.length=length,.flags=flags,.expected_crc=crc};strcpy(j->request.path,path);if(length) memcpy(j->outgoing,data,length);
    j->busy=1;started++;return 0;
}
static void listing(int copied) {
    const struct desk_file_entry entries[]={
        {.name="notes.txt",.device=12,.inode=5,.size=7,.modified=1792326840},
        {.name="Folder",.device=12,.inode=12,.directory=1},
        {.name="Alpha",.device=12,.inode=8,.size=50,.modified=1792326900},
        {.name="notes copy.txt",.device=12,.inode=19,.size=7,.modified=1792326840}};
    int count=copied?4:3;memcpy(t.job.incoming,entries,count*sizeof(*entries));
    t.job.response=(struct desk_file_response){.count=count,.length=count*sizeof(*entries)};t.job.busy=0;tool_files_finish(&t,1);
}
static void choose(uint64_t inode) {
    int index=-1;for(int i=0;i<t.file_count;i++) if(t.entries[i].inode==inode) index=i;
    assert(index>=0);tool_files_action(&t,(struct desk_action){TOOL_LIST,desk_list_select(&t.table.body,index)});
}
static void activate(unsigned id) { tool_files_action(&t,(struct desk_action){id,DESK_WIDGET_ACTIVATED}); }
static void accept(void) { tool_files_prompt(&t,(struct desk_action){DESK_PROMPT_ACCEPT,DESK_WIDGET_ACTIVATED}); }
static int internal_present;
int access(const char *path,int mode) {
    assert(!strcmp(path,"/ssd") && mode==R_OK);
    return internal_present?0:-1;
}
static void init_path(const char *path,int width) {
    memset(&t,0,sizeof(t));refuse_start=0;started=launched=clipboard_id=cancels=0;
    expected_app=DESK_APP_TEXT;expected_path="/fat/notes.txt";
    desk_ui_init(&t.ui);desk_dialog_init(&t.dialog);desk_prompt_init(&t.prompt);desk_picker_init(&t.picker);
    desk_chooser_init(&t.chooser,&t.picker,&t.job,t.chooser_entries,t.chooser_items,t.chooser_details);t.role=DESK_APP_FILES;
    desk_text_buffer_init(&t.path_text,t.path_store[0],t.path_store[1],DESK_FILE_PATH);
    desk_text_buffer_init(&t.name_text,t.name_store[0],t.name_store[1],128);desk_edit_init(&t.path,&t.path_text,0);desk_edit_init(&t.name,&t.name_text,0);
    t.window.width=width;t.window.height=480;t.window.focused=1;t.worker_ready=1;
    tool_files_init(&t,path);
}
static void init(void) {
    internal_present=0;
    init_path("/fat",720);assert(t.job.busy && t.job.request.operation==DESK_FILE_LIST);listing(0);
}
static void bundle_actions(void) {
    init();
    t.entries[0]=(struct desk_file_entry){.name="Sketch.app",.device=12,.inode=72,.directory=1};
    t.file_count=1;file_rows(&t);
    assert(!strcmp(t.table_rows[0].cells[1],"App"));
    bundle_launches=0;choose(72);remounted=1;activate(TOOL_OPEN);
    assert(!bundle_launches && strstr(t.status,"changed"));remounted=0;activate(TOOL_OPEN);
    assert(bundle_launches==1 && !t.job.busy);
    activate(TOOL_SHOW_CONTENTS);
    assert(bundle_launches==1 && t.job.busy && t.job.request.operation==DESK_FILE_LIST &&
           !strcmp(t.job.request.path,"/fat/Sketch.app"));
}
static void package_actions(void) {
    init();
    t.entries[0]=(struct desk_file_entry){.name="Sketch.SRVPKG",.device=12,.inode=72};
    t.file_count=1;file_rows(&t);
    expected_app=DESK_APP_PACKAGES;expected_path="/fat/Sketch.SRVPKG";
    choose(72);activate(TOOL_OPEN);
    assert(launched==1 && !t.job.busy);
    activate(TOOL_LIST);
    assert(launched==2 && !t.job.busy);
}
static void wallpaper_actions(void) {
    init();choose(5);
    assert(!tool_files_wallpaper_enabled(&t));
    activate(TOOL_SET_WALLPAPER);assert(!launched);
    t.entries[0]=(struct desk_file_entry){.name="My photo.PNG",.device=12,.inode=72};
    t.file_count=1;file_rows(&t);choose(72);
    assert(tool_files_wallpaper_enabled(&t));
    expected_app=DESK_APP_SETTINGS;expected_path="/fat/My photo.PNG";
    activate(TOOL_SET_WALLPAPER);assert(launched==1);
}
static void finish_status(unsigned status) {
    t.job.busy=0;t.job.response.status=status;tool_files_finish(&t,1);
}
static void close_failure_tests(void) {
    init();choose(5);activate(TOOL_DUPLICATE);accept();
    assert(t.job.busy && t.job.request.operation==DESK_FILE_COPY);
    t.closing=1;t.job.busy=0;t.job.response.status=DESK_FILE_IO;tool_files_finish(&t,1);
    assert(!t.closing && cancels==1 && strstr(t.status,"could not be verified"));
    init();choose(5);activate(TOOL_DUPLICATE);accept();
    t.closing=1;t.job.busy=0;t.job.response.status=0;tool_files_finish(&t,1);
    assert(t.closing && !cancels && t.job.busy && t.job.request.operation==DESK_FILE_LIST);
    listing(1);assert(t.closing && !cancels && t.quit);
}
static void alias_listing(void) {
    const struct desk_file_entry entries[]={
        {.name="fat",.device=12,.inode=77,.directory=1},{.name="usr",.device=12,.inode=77,.directory=1},
        {.name="note",.device=12,.inode=9,.size=3}};
    memcpy(t.job.incoming,entries,sizeof(entries));
    t.job.response=(struct desk_file_response){.count=3,.length=sizeof(entries)};t.job.busy=0;tool_files_finish(&t,1);
}
static void alias_select(const char *name) {
    for(int i=0;i<t.file_count;i++) if(!strcmp(t.entries[i].name,name)) { desk_list_select(&t.table.body,i);return; }
    assert(0);
}
static void alias_tests(void) {
    init();activate(TOOL_ROOT);alias_listing();assert(!strcmp(t.saved_path,"/") && t.file_count==3);
    alias_select("usr");uint64_t usr=t.table_rows[t.table.body.selected].id;assert(usr!=77);
    activate(TOOL_REFRESH);alias_listing();assert(!strcmp(t.entries[t.table.body.selected].name,"usr"));
    desk_table_sort_indicator(&t.table,2,1);tool_files_action(&t,(struct desk_action){TOOL_LIST,DESK_TABLE_SORT});
    assert(!strcmp(t.entries[t.table.body.selected].name,"usr") && t.table_rows[t.table.body.selected].id==usr);
    activate(TOOL_HOME);listing(0);activate(TOOL_BACK);alias_listing();
    assert(!strcmp(t.entries[t.table.body.selected].name,"usr"));
    alias_select("fat");assert(t.table_rows[t.table.body.selected].id!=usr);
    activate(TOOL_RENAME);assert(t.file_selected.inode==77);desk_text_buffer_set(&t.prompt.text,"renamed",7);accept();
    struct desk_file_change change;memcpy(&change,t.job.outgoing,sizeof(change));assert(change.device==12 && change.inode==77);
}
static void open_recovered(const char *path) {
    unsigned before=launched;int selected=t.table.body.selected;
    expected_app=DESK_APP_TEXT;expected_path=path;
    activate(TOOL_OPEN_WITH);assert(t.modal==4 && !strcmp(t.file_source,path));
    tool_files_dialog(&t,1003);assert(!t.modal && launched==before && t.table.body.selected==selected);
    activate(TOOL_OPEN_WITH);assert(t.modal==4 && !strcmp(t.file_source,path));
    /* Even after recovery, the chooser owns the captured path, not a later row. */
    t.table.body.selected=0;
    tool_files_dialog(&t,TOOL_OPEN_WITH_CHOICE_BASE+DESK_APP_TEXT);
    assert(!t.modal && launched==before+1);t.table.body.selected=selected;
}
static void recovery_selection(int navigate,unsigned operation) {
    init();choose(5);activate(operation==DESK_FILE_COPY?TOOL_DUPLICATE:TOOL_RENAME);
    desk_text_buffer_set(&t.prompt.text,"Alpha",5);accept();finish_status(DESK_FILE_EXISTS);
    assert(strstr(t.status,"already exists") && t.entries[t.table.body.selected].inode==5);
    activate(navigate?TOOL_HOME:TOOL_REFRESH);listing(0);
    if(navigate) assert(t.table.body.selected<0 || t.entries[t.table.body.selected].inode!=8);
    else assert(t.entries[t.table.body.selected].inode==5);
    assert(!strstr(t.status,"renamed") && !strstr(t.status,"Copy verified"));
    if(navigate) {activate(TOOL_BACK);listing(0);assert(t.entries[t.table.body.selected].inode==5);}
    open_recovered("/fat/notes.txt");
}
static void recovery_notice(int failure) {
    init();choose(5);activate(TOOL_DUPLICATE);accept();
    if(failure==0)refuse_start=1;
    finish_status(0);
    if(failure==1)finish_status(DESK_FILE_IO);
    if(failure==3) {t.job.busy=0;tool_files_finish(&t,-1);}
    if(failure==2) {
        t.job.busy=0;t.job.response=(struct desk_file_response){.count=1,.length=1};tool_files_finish(&t,1);
    }
    char failure_message[sizeof(t.status)];strcpy(failure_message,t.status);
    assert(!strcmp(t.saved_path,"/fat") && t.location_count==1);
    refuse_start=0;activate(TOOL_HOME);listing(1);
    assert(!strstr(t.status,"Copy verified"));
    assert(strstr(failure_message,"Copy verified") && strstr(failure_message,"refresh"));
    if(failure==3)assert(strstr(failure_message,"worker stopped"));
    assert(t.table.body.selected<0 || t.entries[t.table.body.selected].inode!=19);
    activate(TOOL_BACK);listing(1);assert(t.entries[t.table.body.selected].inode==5);
    open_recovered("/fat/notes.txt");
}
static void recovery_worker(void) {
    init();choose(5);activate(TOOL_RENAME);desk_text_buffer_set(&t.prompt.text,"Alpha",5);accept();
    t.job.busy=0;tool_files_finish(&t,-1);assert(strstr(t.status,"worker stopped"));
    activate(TOOL_REFRESH);listing(0);assert(t.entries[t.table.body.selected].inode==5);
}
static void picker_listing(void) {
    const struct desk_file_entry entries[]={
        {.name="Folder",.device=12,.inode=12,.directory=1}, {.name="notes.txt",.device=12,.inode=5,.size=7}};
    memcpy(t.job.incoming,entries,sizeof(entries));
    t.job.response=(struct desk_file_response){.count=2,.length=sizeof(entries)};
    t.job.busy=0;tool_picker_finish(&t,1);
}
static void picker_open(unsigned action) {
    activate(action);assert(t.picker_mode==DESK_PICKER_FOLDER && t.chooser.pending && t.job.busy);
    picker_listing();assert(t.picker.listed && !t.chooser.pending);
}
static void picker_browse(const char *path) {
    desk_text_buffer_set(&t.picker.location_text,path,strlen(path));
    desk_ui_focus(&t.picker.ui,DESK_PICKER_LOCATION);
    struct srv_key_event enter={.usage=SRV_KEY_ENTER,.flags=SRV_KEY_DOWN_EVENT};
    tool_picker_result(&t,desk_picker_key(&t.picker,&enter));
}
static void picker_accept(void) {
    /* Use the actual widget's primary action, including its current-directory policy. */
    desk_ui_focus(&t.picker.ui,DESK_PICKER_OK);
    struct srv_key_event enter={.usage=SRV_KEY_ENTER,.flags=SRV_KEY_DOWN_EVENT};
    tool_picker_result(&t,desk_picker_key(&t.picker,&enter));
}
static void destination(void) {
    picker_browse("/fat/other/../dest");assert(t.chooser.pending && !strcmp(t.job.request.path,"/fat/dest"));
    picker_listing();picker_accept();
}
static void transfer_tests(void) {
    struct desk_file_change change;
    for(unsigned action=TOOL_COPY_TO;action<=TOOL_MOVE_TO;action++) {
        init();choose(5);int selected=t.table.body.selected;unsigned before=started;
        activate(action);assert(t.picker_mode==DESK_PICKER_FOLDER && t.chooser.pending);
        tool_picker_cancel(&t);assert(!t.picker_mode && t.chooser.pending && t.job.busy);
        activate(action);assert(started==before+1 && !t.picker_mode);
        picker_listing();assert(!t.chooser.pending && !t.job.busy && t.table.body.selected==selected);
        picker_open(action);picker_accept();assert(t.picker_mode && strstr(t.picker.status,"different"));
        unsigned after=started;picker_browse("relative");assert(started==after && strstr(t.picker.status,"absolute"));
        picker_browse("/fat/other/../dest");assert(t.chooser.pending);
        t.entries[selected].inode=99;t.entries[selected].size=42;t.table.body.selected=0;
        picker_listing();assert(t.entries[selected].inode==99 && t.entries[selected].size==42);
        picker_accept();
        assert(t.job.busy && t.job.request.operation==(action==TOOL_COPY_TO?DESK_FILE_COPY:DESK_FILE_RENAME));
        memcpy(&change,t.job.outgoing,sizeof(change));
        assert(!strcmp(t.job.request.path,"/fat/notes.txt") && !strcmp(change.destination,"/fat/dest/notes.txt"));
        assert(change.inode==5 && change.size==7 && change.modified==1792326840);
        t.table.body.selected=selected;t.entries[selected].inode=5;t.entries[selected].size=7;
        finish_status(0);assert(t.job.busy && !strcmp(t.job.request.path,"/fat/dest"));listing(0);
        assert(!strcmp(t.saved_path,"/fat/dest") && t.entries[t.table.body.selected].inode==5);
        assert(strstr(t.status,action==TOOL_COPY_TO?"File copied":"File moved"));
        activate(TOOL_BACK);listing(0);assert(!strcmp(t.saved_path,"/fat"));
    }
    /* Folder row activation browses; a failed listing retains the captured source. */
    init();choose(5);picker_open(TOOL_COPY_TO);
    assert(t.picker.list.count==1 && t.picker.list.items[0].folder);
    desk_list_select(&t.picker.list,0);desk_ui_focus(&t.picker.ui,DESK_PICKER_LIST);
    struct srv_key_event enter={.usage=SRV_KEY_ENTER,.flags=SRV_KEY_DOWN_EVENT};
    tool_picker_result(&t,desk_picker_key(&t.picker,&enter));
    assert(t.chooser.pending && !strcmp(t.job.request.path,"/fat/Folder"));
    t.job.busy=0;t.job.response.status=DESK_FILE_IO;tool_picker_finish(&t,1);
    assert(t.picker_mode && !t.chooser.pending && t.file_selected.inode==5 && !strcmp(t.file_source,"/fat/notes.txt"));
    picker_browse("/fat/dest");picker_listing();picker_accept();
    memcpy(&change,t.job.outgoing,sizeof(change));assert(change.inode==5 && !strcmp(change.destination,"/fat/dest/notes.txt"));
    init();choose(5);picker_open(TOOL_COPY_TO);unsigned over_before=started;
    char overlong[DESK_FILE_PATH];memset(overlong,'x',sizeof(overlong));overlong[0]='/';overlong[sizeof(overlong)-1]=0;
    picker_browse(overlong);assert(t.chooser.pending);picker_listing();picker_accept();
    assert(started==over_before+1 && t.picker_mode && strstr(t.picker.status,"too long"));
    picker_browse("/fat/dest");picker_listing();refuse_start=1;picker_accept();
    assert(!t.picker_mode && !t.job.busy && !t.transfer_folder[0] && !t.transfer_action && strstr(t.status,"worker"));
    assert(t.entries[t.table.body.selected].inode==5);refuse_start=0;
    for(unsigned action=TOOL_COPY_TO;action<=TOOL_MOVE_TO;action++) {
        init();choose(5);t.entries[t.table.body.selected].size=DESK_FILE_COPY_BYTES;
        picker_open(action);destination();
        memcpy(&change,t.job.outgoing,sizeof(change));assert(t.job.busy && change.size==DESK_FILE_COPY_BYTES);
    }
    init();choose(12);unsigned before=started;activate(TOOL_COPY_TO);assert(!t.picker_mode && started==before);
    choose(5);t.entries[t.table.body.selected].size=DESK_FILE_COPY_BYTES+1;activate(TOOL_MOVE_TO);assert(!t.picker_mode && started==before);
    for(int status=0;status<5;status++) {
        init();choose(5);picker_open(TOOL_COPY_TO);destination();
        if(status==0) finish_status(DESK_FILE_EXISTS);
        if(status==1) finish_status(DESK_FILE_CHANGED);
        if(status==2) finish_status(DESK_FILE_BUSY);
        if(status==3) finish_status(DESK_FILE_IO);
        if(status==4) finish_status(DESK_FILE_INVALID);
        assert(!t.transfer_action && !t.transfer_folder[0] && !t.file_select_name[0]);
        assert(strstr(t.status,status==0?"destination already contains":status==1?"changed":status==2?"open":status==3?"outcome is unknown":"transfer path is unavailable"));
        activate(TOOL_REFRESH);listing(0);assert(t.entries[t.table.body.selected].inode==5 && !strstr(t.status,"File copied"));
    }
    init();choose(5);picker_open(TOOL_MOVE_TO);destination();
    finish_status(0);finish_status(DESK_FILE_IO);assert(strstr(t.status,"File moved") && strstr(t.status,"refresh"));
    assert(!t.transfer_folder[0] && !t.file_select_name[0]);activate(TOOL_HOME);listing(0);
    assert(!strstr(t.status,"File moved") && strcmp(t.saved_path,"/fat/dest"));
    for(int failure=0;failure<2;failure++) {
        init();choose(5);picker_open(TOOL_COPY_TO);destination();finish_status(0);
        if(failure==0) {t.job.busy=0;tool_files_finish(&t,-1);}
        else {t.job.busy=0;t.job.response=(struct desk_file_response){.count=1,.length=1};tool_files_finish(&t,1);}
        assert(strstr(t.status,"File copied") && strstr(t.status,"refresh") && !t.transfer_folder[0] && !t.file_select_name[0]);
        activate(TOOL_HOME);listing(0);assert(!strstr(t.status,"File copied") && strcmp(t.saved_path,"/fat/dest"));
    }
}

static void usb_volumes(void) {
    init();
    assert(!t.usb_count);
    usb_test[1]=(12<<8)|SRV_USB_RW;
    usb_test[3]=(14<<8)|SRV_USB_RO;
    ticks+=10;tool_files_media_tick(&t);
    assert(t.usb_count==2 && t.usb_index==1 && !strcmp(t.usb_label,"USB 12"));
    for(int width=360;width<=720;width+=360) {
        t.window.width=width;
        tool_layout(&t);
        assert(t.buttons[15].frame.w>0 && t.buttons[17].frame.x+t.buttons[17].frame.w<=width-16);
    }
    activate(TOOL_USB_NEXT);
    assert(t.usb_index==3 && !strcmp(t.usb_label,"USB 14 (read only)"));
    activate(TOOL_USB_OPEN);
    assert(t.job.busy && !strcmp(t.job.request.path,"/usb14"));
    listing(0);
    activate(TOOL_USB_EJECT);
    assert(SRV_USB_STATE(usb_test[3])==SRV_USB_EJECTING);
    usb_test[3]=(14<<8)|SRV_USB_BUSY;
    ticks+=10;tool_files_media_tick(&t);
    assert(!t.job.busy && !strcmp(t.usb_label,"Drive in use"));
    usb_test[3]=(15<<8)|SRV_USB_RW;
    activate(TOOL_USB_EJECT);
    assert(SRV_USB_STATE(usb_test[3])==SRV_USB_RW);
    ticks+=10;tool_files_media_tick(&t);
    assert(t.job.busy && !strcmp(t.job.request.path,desk_home()));
    listing(0);
    usb_test[1]=usb_test[3]=0;
    ticks+=10;tool_files_media_tick(&t);
    assert(!t.usb_count && !t.buttons[15].frame.w);
    usb_test[0]=(21<<8)|SRV_USB_RW;
    usb_test[SRV_USB_VOLUMES-1]=(28<<8)|SRV_USB_RW;
    ticks+=10;tool_files_media_tick(&t);
    usb_select(&t,0);
    activate(TOOL_USB_NEXT);
    assert(t.usb_index==SRV_USB_VOLUMES-1);
    activate(TOOL_USB_OPEN);
    assert(t.job.busy && !strcmp(t.job.request.path,"/usb28"));
    listing(0);
    usb_test[0]=(21<<8)|SRV_USB_SAFE;
    usb_test[SRV_USB_VOLUMES-1]=(28<<8)|SRV_USB_SAFE;
    ticks+=10;tool_files_media_tick(&t);
    assert(t.job.busy && !strcmp(t.job.request.path,desk_home()));
    listing(0);
    usb_test[0]=usb_test[SRV_USB_VOLUMES-1]=0;
    ticks+=10;tool_files_media_tick(&t);
    puts("Files USB PASS insertion, narrow and wide layouts, selection, busy and stale eject, removal");
}

static void page_actions(void) {
    init();
    t.file_more=1;t.ssd_present=1;
    for(int width=400;width<=720;width+=320) {
        t.window.width=width;
        tool_files_layout(&t);
        assert(t.buttons[20].enabled && !t.buttons[19].enabled && t.buttons[18].enabled==(width>=640));
        assert(t.buttons[20].frame.y+t.buttons[20].frame.h<=t.table.frame.y);
    }
    activate(TOOL_PAGE_NEXT);
    assert(t.job.busy && t.job.request.flags==DESK_FILE_LIST_PAGE && t.job.request.list_offset==DESK_FILE_ENTRIES);
    t.job.busy=0;tool_files_finish(&t,-1);
    assert(!t.file_offset && t.file_more);
    activate(TOOL_PAGE_NEXT);listing(0);
    assert(t.file_offset==DESK_FILE_ENTRIES && !t.file_more && t.buttons[19].enabled);
    activate(TOOL_SSD);assert(!strcmp(t.job.request.path,"/ssd"));listing(0);
    choose(5);
    assert(tool_files_on_ssd(&t) && !t.buttons[3].enabled);
    for(int i=4;i<=6;i++)assert(!t.buttons[i].enabled);
    unsigned changes[]={TOOL_RENAME,TOOL_DUPLICATE,TOOL_MOVE_TO,TOOL_DELETE,TOOL_MKDIR,TOOL_NAME};
    for(unsigned i=0;i<sizeof(changes)/sizeof(changes[0]);i++) {
        activate(changes[i]);assert(!t.job.busy && !t.modal && !t.prompt_mode && !t.picker_mode);
    }
    activate(TOOL_BACK);assert(t.job.request.list_offset==DESK_FILE_ENTRIES);listing(0);
    assert(!tool_files_on_ssd(&t) && t.buttons[3].enabled);
    activate(TOOL_PAGE_BACK);assert(!t.job.request.list_offset);listing(0);
    assert(!t.file_offset);
}
static void ssd_listing(const char *path,const char *item,int folder,int more) {
    assert(t.job.busy && !strcmp(t.job.request.path,path));
    struct desk_file_entry entries[DESK_FILE_ENTRIES]={0};
    unsigned count=more?DESK_FILE_ENTRIES:1;
    for(unsigned i=0;i<count;i++) {
        entries[i].device=12;entries[i].inode=20+i;entries[i].directory=folder;
        snprintf(entries[i].name,sizeof(entries[i].name),"doc%u",i);
    }
    if(item)strcpy(entries[0].name,item);
    memcpy(t.job.incoming,entries,count*sizeof(*entries));
    t.job.response=(struct desk_file_response){.count=count,.length=count*sizeof(*entries),.truncated=more};
    t.job.busy=0;tool_files_finish(&t,1);
    assert(tool_files_on_ssd(&t) && !t.buttons[3].enabled);
}
static void ssd_navigation(int width) {
    internal_present=0;
    init_path("--ssd-places",width);
    assert(!t.job.busy && !t.ssd_present && !launched);
    internal_present=1;
    init_path("--ssd-places",width);
    assert(t.ssd_navigation==5 && t.ssd_present);
    expected_path="/ssd/usr/share/common-licenses/LGPL";
    ssd_listing("/ssd","usr",1,0);
    ssd_listing("/ssd/usr","share",1,0);
    ssd_listing("/ssd/usr/share","doc",1,0);
    ssd_listing("/ssd/usr/share/doc",NULL,1,1);
    assert(t.job.request.list_offset==DESK_FILE_ENTRIES);
    ssd_listing("/ssd/usr/share/doc","more",1,0);
    ssd_listing("/ssd/usr/share","common-licenses",1,0);
    ssd_listing("/ssd/usr/share/common-licenses","LGPL",0,0);
    assert(!t.ssd_navigation && launched==1 && !t.job.busy);
    strcpy(t.saved_path,"/ssd2");assert(!tool_files_on_ssd(&t));
}
static void view_tests(void) {
    init();
    assert(t.grid_mode==FILE_ICONS && t.grid.collection.used==3 && t.grid.collection.columns>1);
    assert(t.filter.enabled && t.path.frame.x+t.path.frame.w<t.filter.frame.x);
    struct desk_rect tile=t.tiles[0].frame;
    struct desk_widget_event click={.type=DESK_WIDGET_POINTER,.x=tile.x+8,.y=tile.y+8,.down=1,.pressed=1};
    assert(tool_files_grid_pointer(&t,click,100) && t.table.body.selected==0);
    click.down=click.pressed=0;
    assert(tool_files_grid_pointer(&t,click,150) && !t.job.busy);
    assert(tool_files_grid_key(&t,&(struct srv_key_event){.usage=SRV_KEY_RIGHT,.flags=SRV_KEY_DOWN_EVENT}));
    assert(t.table.body.selected==1);
    for(int view=FILE_LIST;view<=FILE_DETAILS;view++) {
        assert(desk_tabs_select(&t.file_views,view)>0);
        tool_files_action(&t,(struct desk_action){TOOL_FILE_VIEW,DESK_WIDGET_CHANGED});
        assert(t.table.body.selected==1 && t.grid_mode==(view==FILE_LIST?FILE_LIST:0));
    }
    assert(desk_tabs_select(&t.file_views,FILE_ICONS)>0);
    tool_files_action(&t,(struct desk_action){TOOL_FILE_VIEW,DESK_WIDGET_CHANGED});
    desk_text_buffer_set(&t.filter_text,"NOTES",5);
    tool_files_action(&t,(struct desk_action){TOOL_FILTER,DESK_EDIT_SUBMIT});
    assert(t.job.busy);listing(0);
    assert(t.file_count==1 && !strcmp(t.entries[0].name,"notes.txt"));
    activate(TOOL_ROOT);listing(0);
    assert(!t.filter_text.length && t.file_count==3);
    activate(TOOL_BACK);listing(0);
    assert(t.file_count==1 && !strcmp(t.filter_text.data,"NOTES"));
    desk_text_buffer_set(&t.filter_text,"",0);activate(TOOL_REFRESH);listing(0);
    for(int i=0;i<2;i++) {
        click.down=click.pressed=1;
        assert(tool_files_grid_pointer(&t,click,1000+i*100));
        click.down=click.pressed=0;
        assert(tool_files_grid_pointer(&t,click,1010+i*100));
    }
    assert(t.job.busy && !strcmp(t.job.request.path,"/fat/Folder"));listing(0);
    int parent=t.path.frame.x+4+desk_text_width(&desk_font_16,"/")+22;
    assert(tool_files_path_click(&t,parent,t.path.frame.y+10));
    assert(t.job.busy && !strcmp(t.job.request.path,"/fat"));listing(0);
    t.window.width=2560;t.window.height=1600;tool_layout(&t);
    assert(t.grid_mode==FILE_ICONS);
    t.window.height=416;
    for(int w=280;w<=840;w+=8) {
        t.window.width=w;tool_layout(&t);
        assert(t.grid_mode==FILE_ICONS && t.name.frame.w>0);
        assert(t.buttons[3].frame.x+t.buttons[3].frame.w<=t.more_button.frame.x);
        assert(t.path.frame.w>0 && t.file_views.frame.x+t.file_views.frame.w<=w);
    }
}
int main(int argc,char **argv) {
    view_tests();
    ssd_navigation(400);ssd_navigation(720);
    page_actions();
    if(argc==2) {
        if(!strcmp(argv[1],"selection")) {
            recovery_selection(0,DESK_FILE_RENAME);recovery_selection(1,DESK_FILE_RENAME);
            recovery_selection(0,DESK_FILE_COPY);recovery_selection(1,DESK_FILE_COPY);
        } else if(!strcmp(argv[1],"notice")) {
            for(int i=0;i<4;i++)recovery_notice(i);
        } else assert(0);
        puts("files recovery: PASS");return 0;
    }
    recovery_selection(0,DESK_FILE_RENAME);recovery_selection(1,DESK_FILE_RENAME);
    recovery_selection(0,DESK_FILE_COPY);recovery_selection(1,DESK_FILE_COPY);
    for(int i=0;i<4;i++)recovery_notice(i);
    usb_volumes();
    recovery_worker();
    transfer_tests();alias_tests();close_failure_tests();bundle_actions();package_actions();wallpaper_actions();
    init();
    assert(t.file_count==3 && t.entries[0].directory && !strcmp(t.entries[1].name,"Alpha"));
    assert(!strcmp(t.file_dates[2],"2026-10-18 12:34"));choose(5);activate(TOOL_OPEN);assert(launched==1);
    activate(TOOL_OPEN_WITH);assert(t.modal==4 && t.dialog.count==2 && t.dialog.cancel==1003);
    assert(t.dialog.choices[1].id==TOOL_OPEN_WITH_CHOICE_BASE+DESK_APP_TEXT);
    tool_files_dialog(&t,TOOL_OPEN_WITH_CHOICE_BASE+DESK_APP_CALCULATOR);assert(t.modal==4 && launched==1);
    tool_files_dialog(&t,1003);assert(!t.modal && launched==1 && !t.job.busy);
    t.grid_pressed=t.table.body.selected;
    tool_files_drop(&t,0);assert(!drop_requests);
    t.job.busy=1;tool_files_drop(&t,42);t.job.busy=0;assert(!drop_requests);
    tool_files_drop(&t,42);assert(drop_requests==1);
    t.grid_pressed=-1;tool_files_drop(&t,42);assert(drop_requests==1);
    choose(12);tool_files_mark(&t,0);assert(t.mark_count==0);
    choose(8);tool_files_mark(&t,0);choose(5);tool_files_mark(&t,0);
    assert(t.mark_count==2 && !strcmp(t.table_rows[t.table.body.selected].cells[1],"Marked"));
    t.grid_pressed=t.table.body.selected;
    tool_files_drop(&t,42);assert(drop_requests==3);
    tool_files_mark(&t,1);assert(!t.mark_count);
    t.grid_pressed=-1;
    strcpy(t.window.configure.text," txt md ");
    activate(TOOL_OPEN_WITH);assert(t.modal==4 && t.dialog.count==3);
    assert(t.dialog.choices[2].id==FILES_MORE_APPS);
    desk_dialog_configure(&t.dialog,(struct desk_rect){0,0,320,240});
    struct desk_rect more=t.dialog.buttons[2].frame,text=t.dialog.buttons[1].frame;
    assert(t.dialog.buttons[2].enabled && more.w>0 && more.h>0);
    assert(more.x>=text.x+text.w && more.x+more.w<=320 && more.y+more.h<=240);
    tool_files_dialog(&t,FILES_MORE_APPS);assert(!t.modal && document_requests==1 && launched==1);
    strcpy(t.window.configure.text," txtx md ");
    activate(TOOL_OPEN_WITH);assert(t.dialog.count==2);tool_files_dialog(&t,1003);
    t.window.configure.text[0]=0;
    activate(TOOL_OPEN_WITH);int saved_selection=t.table.body.selected;t.table.body.selected=0;
    tool_files_dialog(&t,TOOL_OPEN_WITH_CHOICE_BASE+DESK_APP_TEXT);assert(!t.modal && launched==2);
    t.table.body.selected=saved_selection;
    strcpy(t.entries[saved_selection].name,"Photo.PNG");expected_path="/fat/Photo.PNG";
    activate(TOOL_OPEN_WITH);assert(t.modal==4 && t.dialog.count==3 && !strcmp(t.dialog.choices[1].label,"Preview") && strstr(t.dialog.message,"Preview is the default"));
    expected_app=DESK_APP_PREVIEW;tool_files_dialog(&t,TOOL_OPEN_WITH_CHOICE_BASE+DESK_APP_PREVIEW);assert(!t.modal && launched==3);
    activate(TOOL_OPEN_WITH);expected_app=DESK_APP_TEXT;
    tool_files_dialog(&t,TOOL_OPEN_WITH_CHOICE_BASE+DESK_APP_TEXT);assert(!t.modal && launched==4);
    strcpy(t.window.configure.text," txt png ");
    requested_path="/fat/Photo.PNG";
    activate(TOOL_OPEN_WITH);
    assert(!t.modal && document_requests==2 && launched==4);
    t.window.configure.text[0]=0;
    expected_path="/fat/notes.txt";strcpy(t.entries[saved_selection].name,"notes.txt");
    t.job.busy=1;activate(TOOL_OPEN_WITH);assert(!t.modal && launched==4);t.job.busy=0;
    t.table.body.selected=0;activate(TOOL_OPEN_WITH);assert(!t.modal && launched==4);
    t.table.body.selected=saved_selection;
    desk_table_sort_indicator(&t.table,2,1);tool_files_action(&t,(struct desk_action){TOOL_LIST,DESK_TABLE_SORT});
    assert(t.entries[0].directory && t.entries[t.table.body.selected].inode==5);
    activate(TOOL_RENAME);assert(t.prompt_mode==DESK_FILE_RENAME && t.file_selected.inode==5 && !strcmp(t.prompt.text.data,"notes.txt"));
    tool_files_prompt(&t,(struct desk_action){DESK_PROMPT_FIELD,DESK_EDIT_COPY});assert(clipboard_id==TOOL_PROMPT);
    unsigned before=started;desk_text_buffer_set(&t.prompt.text,"bad/name",8);accept();assert(started==before && t.prompt_mode && strstr(t.status,"ASCII"));
    tool_files_prompt(&t,(struct desk_action){DESK_PROMPT_CANCEL,DESK_WIDGET_ACTIVATED});assert(!t.prompt_mode && !t.job.busy);
    activate(TOOL_RENAME);desk_text_buffer_set(&t.prompt.text,"renamed.txt",11);accept();
    assert(t.job.busy && t.job.request.operation==DESK_FILE_RENAME && !t.prompt_mode);
    struct desk_file_change change;memcpy(&change,t.job.outgoing,sizeof(change));assert(change.inode==5 && !strcmp(change.destination,"/fat/renamed.txt"));
    t.job.busy=0;t.job.response.status=DESK_FILE_EXISTS;tool_files_finish(&t,1);assert(strstr(t.status,"already exists"));
    activate(TOOL_DUPLICATE);assert(!strcmp(t.prompt.text.data,"notes copy.txt"));accept();assert(t.job.request.operation==DESK_FILE_COPY);
    t.job.busy=0;t.job.response.status=0;tool_files_finish(&t,1);assert(t.job.busy && t.job.request.operation==DESK_FILE_LIST);listing(1);
    assert(t.entries[t.table.body.selected].inode==19 && strstr(t.status,"Copy verified"));
    open_recovered("/fat/notes copy.txt");
    activate(TOOL_DELETE);assert(t.modal==3 && t.dialog.buttons[0].focused && t.dialog.cancel==1003);
    tool_files_dialog(&t,1003);assert(!t.modal && !t.job.busy);
    activate(TOOL_DELETE);tool_files_dialog(&t,1004);assert(t.job.request.operation==DESK_FILE_DELETE && !t.modal);
    t.job.busy=0;t.job.response.status=DESK_FILE_CHANGED;tool_files_finish(&t,1);assert(strstr(t.status,"Refresh"));
    choose(12);before=started;activate(TOOL_DUPLICATE);assert(!t.prompt_mode && started==before && strstr(t.status,"16 MiB"));
    choose(5);int selected=t.table.body.selected;t.entries[selected].size=2*1024*1024;
    activate(TOOL_DUPLICATE);assert(t.prompt_mode==DESK_FILE_COPY);accept();
    memcpy(&change,t.job.outgoing,sizeof(change));assert(change.size==2*1024*1024);
    t.job.busy=0;t.job.response.status=DESK_FILE_IO;tool_files_finish(&t,1);
    t.entries[selected].size=DESK_FILE_COPY_BYTES+1;before=started;activate(TOOL_DUPLICATE);
    assert(!t.prompt_mode && started==before && strstr(t.status,"16 MiB"));t.entries[selected].size=7;
    t.entries[0].modified=INT64_MAX;file_rows(&t);
    for(int i=0;i<t.file_count;i++) if(t.entries[i].modified==INT64_MAX) assert(!strcmp(t.file_dates[i],"—"));
    struct desk_file_entry bad[2]={{.name="a",.device=12,.inode=1},{.name="a",.device=12,.inode=2}};memcpy(t.job.incoming,bad,sizeof(bad));t.job.response.count=2;t.job.response.length=sizeof(bad);
    assert(tool_listing_decode(&t)<0);
    /* Successful navigation is the only operation that moves history. */
    assert(t.location_count==1 && t.location_index==0 && !strcmp(t.locations[0].path,"/fat"));
    choose(5);activate(TOOL_HOME);assert(t.job.busy && t.location_count==1);listing(0);
    assert(!strcmp(t.saved_path,"/fat/home") && t.location_index==1 && t.location_count==2);
    activate(TOOL_BACK);assert(t.location_index==1 && t.location_pending==0);listing(0);
    assert(t.location_index==0 && !strcmp(t.saved_path,"/fat") && t.entries[t.table.body.selected].inode==5);
    activate(TOOL_FORWARD);t.job.busy=0;t.job.response.status=DESK_FILE_IO;tool_files_finish(&t,1);
    assert(t.location_index==0 && t.location_count==2 && !strcmp(t.saved_path,"/fat"));
    activate(TOOL_FORWARD);listing(0);assert(t.location_index==1);
    activate(TOOL_REFRESH);listing(0);assert(t.location_count==2);
    activate(TOOL_BACK);listing(0);activate(TOOL_ROOT);listing(0);
    assert(t.location_index==1 && t.location_count==2 && !strcmp(t.saved_path,"/"));
    unsigned before_invalid=started;assert(list_directory(&t,"relative")<0 && started==before_invalid);
    assert(!list_directory(&t,"//fat/home/.././"));assert(!strcmp(t.job.request.path,"/fat"));listing(0);
    assert(t.location_count==3 && !strcmp(t.saved_path,"/fat"));
    for(int i=0;i<40;i++) { char path[64];snprintf(path,sizeof(path),"/fat/folder%d",i);assert(!list_directory(&t,path));listing(0); }
    assert(t.location_count==TOOL_HISTORY && t.location_index==TOOL_HISTORY-1 && !strcmp(t.locations[0].path,"/fat/folder16"));
    activate(TOOL_BACK);t.job.busy=0;t.job.response=(struct desk_file_response){.count=1,.length=1};tool_files_finish(&t,1);
    assert(t.location_index==TOOL_HISTORY-1 && !strcmp(t.saved_path,"/fat/folder39") && t.file_count==3);
    char normalized[DESK_FILE_PATH];assert(!normalize_path("/../../fat//x/../",normalized) && !strcmp(normalized,"/fat"));
    assert(normalize_path("/bad\npath",normalized)<0);
    t.window.width=400;tool_files_layout(&t);assert(!t.buttons[9].enabled && !t.buttons[4].enabled && t.table.frame.x==16);
    t.window.width=720;tool_files_layout(&t);assert(t.buttons[9].enabled && t.table.frame.x==164);
    puts("files: PASS navigation history/failure/branching/bounds, places/responsive layout, table metadata/order/selection, open, prompts, lexical validation, guarded payload, collision, verified copy selection, safe delete and limits");
    return 0;
}
