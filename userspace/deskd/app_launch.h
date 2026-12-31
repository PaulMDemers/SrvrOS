#ifndef DESKD_APP_LAUNCH_H
#define DESKD_APP_LAUNCH_H

#include <srvros/account_store_session.h>
#include <srvros/desktop_apps.h>
#include <srvros/desk_launch_owner.h>
#include <srvros/desk_log.h>
#include <srvros/app_store.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/stat.h>

/* Optional system apps use explicit bundle paths. Keep their identities
 * separate from both built-in application numbers and profile lookups. */
static const struct toolkit_app {
    const char *root, *id, *name;
    int text_drop;
} toolkit_apps[] = {
    {SRV_BUNDLE_SYSTEM_ROOT "/GtkEditor.app", "srvros.gtkeditor", "GTK Editor", 1},
    {SRV_BUNDLE_SYSTEM_ROOT "/QtEditor.app", "srvros.qteditor", "Qt Editor", 1},
    {SRV_BUNDLE_SYSTEM_ROOT "/ImageViewer.app", "srvros.imageviewer", "Image Viewer", 0},
};
#define TOOLKIT_COUNT (sizeof(toolkit_apps) / sizeof(toolkit_apps[0]))
#define LAUNCHER_APP_SLOTS (DESK_APP_COUNT + SRV_BUNDLE_PROFILE_MAX + TOOLKIT_COUNT)

static const struct toolkit_app *toolkit_by_id(const char *id) {
    for (unsigned i = 0; i < TOOLKIT_COUNT; ++i)
        if (!strcmp(toolkit_apps[i].id, id)) return &toolkit_apps[i];
    return NULL;
}

static int toolkit_matches(const struct toolkit_app *app, const struct srv_bundle *bundle) {
    char path[SRV_BUNDLE_PATH];
    if (strcmp(bundle->id, app->id)) return 0;
    snprintf(path, sizeof(path), "%s/Contents/bin/bridge", app->root);
    if (strcmp(bundle->executable, path)) return 0;
    snprintf(path, sizeof(path), "%s/Contents/bin/client", app->root);
    struct stat st;
    return !stat(path, &st) && S_ISREG(st.st_mode) && st.st_size > 0;
}

/* Files can offer More apps without doing any manifest I/O in its input
 * loop. This is a bounded hint only. Reopen the bundles for every choice. */
static unsigned toolkit_catalog(const char *root,char *extensions,size_t capacity) {
    size_t used=0;
    if(capacity)extensions[0]=0;
    unsigned mask = 0;
    for (unsigned i = 0; i < TOOLKIT_COUNT; ++i) {
        struct srv_bundle bundle;
        if (root && strcmp(root,toolkit_apps[i].root)) continue;
        if (srv_bundle_open(toolkit_apps[i].root, &bundle) != SRV_BUNDLE_OK ||
            !toolkit_matches(&toolkit_apps[i], &bundle)) continue;
        mask |= 1u << i;
        if(!capacity)continue;
        for(unsigned n=0;n<SRV_BUNDLE_DOCUMENT_TYPES && bundle.documents[n][0];n++) {
            char word[SRV_BUNDLE_EXTENSION+2];
            snprintf(word,sizeof(word)," %s ",bundle.documents[n]);
            size_t length=strlen(word);
            if(used+length>=capacity || strstr(extensions,word))continue;
            strcpy(extensions+used,word);
            used+=length-1; /* Share the trailing space with the next word. */
        }
    }
    return mask;
}

#define DOCUMENT_HANDLERS (LAUNCHER_APP_SLOTS + 2)
enum document_action { DOCUMENT_OPEN, DOCUMENT_CHOOSE, DOCUMENT_SAVE };
struct document_handler { unsigned application; char id[SRV_BUNDLE_ID], name[64]; };
struct document_choices {
    unsigned count;
    int preferred, saved;
    struct document_handler items[DOCUMENT_HANDLERS];
};

static void builtin_document_handler(struct document_handler *handler, unsigned app) {
    const struct desk_application_info *info=desk_application_info(app);
    *handler=(struct document_handler){.application=app};
    strcpy(handler->id,info->key);strcpy(handler->name,info->title);
}

static int resolve_document_handler(const struct srv_profile_session *profile,const char *id,
                                    const char *path,struct document_handler *handler) {
    unsigned app=desk_application_by_key(id);
    if(app && app!=DESK_APP_SKETCH) {
        if(!desk_application_document_rank(app,path))return 0;
        builtin_document_handler(handler,app);return 1;
    }
    struct srv_bundle bundle;
    const struct toolkit_app *toolkit=toolkit_by_id(id);
    if(toolkit) {
        if(srv_bundle_open(toolkit->root,&bundle)!=SRV_BUNDLE_OK || !toolkit_matches(toolkit,&bundle))return 0;
    } else {
        enum srv_bundle_result status=app==DESK_APP_SKETCH?srv_bundle_open(SRV_BUNDLE_SKETCH,&bundle):
            (srv_profile_has_store(profile)?srv_bundle_find_profile(profile->home,id,&bundle):SRV_BUNDLE_MISSING);
        if(status!=SRV_BUNDLE_OK || strcmp(id,bundle.id))return 0;
    }
    if(!srv_bundle_accepts_document(&bundle,path))return 0;
    *handler=(struct document_handler){.application=app};
    strcpy(handler->id,bundle.id);strcpy(handler->name,bundle.name);return 1;
}

static void document_options(const struct srv_profile_session *profile,const char *path,struct document_choices *options) {
    *options=(struct document_choices){.preferred=-1};
    unsigned apps[DESK_APP_COUNT];
    unsigned count=desk_application_handlers(path,apps,DESK_APP_COUNT);
    for(unsigned i=0;i<count;i++)builtin_document_handler(&options->items[options->count++],apps[i]);
    if(resolve_document_handler(profile,"srvros.sketch",path,&options->items[options->count]))options->count++;
    /* Preserve the built-in ranking. Optional apps participate only
     * for extensions advertised by their currently installed manifests. */
    for(unsigned i=0;i<TOOLKIT_COUNT;i++)
        if(resolve_document_handler(profile,toolkit_apps[i].id,path,&options->items[options->count]))options->count++;
    struct srv_bundle_catalog catalog;
    if(srv_profile_has_store(profile) && srv_bundle_catalog_documents(profile->home,path,&catalog)==SRV_BUNDLE_OK) {
        for(unsigned i=0;i<catalog.count;i++) {
            struct document_handler *handler=&options->items[options->count++];
            strcpy(handler->id,catalog.items[i].id);strcpy(handler->name,catalog.items[i].name);
        }
    }
    char id[SRV_BUNDLE_ID];
    if(srv_profile_has_store(profile) && srv_bundle_document_default(profile->home,path,id)) {
        options->saved=1;
        for(unsigned i=0;i<options->count;i++)if(!strcmp(options->items[i].id,id)) {options->preferred=(int)i;return;}
        if(resolve_document_handler(profile,id,path,&options->items[options->count]))
            options->preferred=(int)options->count++;
    }
}

/* Only the released paths and matching manifest IDs bind built-in identities. */
static unsigned released_bundle_application(const char *path) {
    static const char mounted[] = SRV_BUNDLE_SYSTEM_ROOT "/";
    static const char canonical[] = "/usr/apps/";
    const char *name;
    if (!strncmp(path, mounted, sizeof(mounted) - 1)) name = path + sizeof(mounted) - 1;
    else if (!strncmp(path, canonical, sizeof(canonical) - 1)) name = path + sizeof(canonical) - 1;
    else return 0;
    for (unsigned id = 1; id <= DESK_APP_COUNT; id++)
        if (!strcmp(name, desk_application_info(id)->bundle)) return id;
    return 0;
}

static long desktop_launch_application_unlocked(struct desk_launch_owner *owner,int *application,
                                       const char *path,const char *bundle_path,
                                       const struct srv_profile_session *profile,struct desk_file_identity identity) {
    struct srv_bundle bundle;
    const struct desk_application_info *info=desk_application_info(*application);
    int explicit_bundle=!!*bundle_path;
    char released_path[SRV_BUNDLE_PATH];
    if(!explicit_bundle && info) {
        int n = snprintf(released_path, sizeof(released_path), "%s/%s", SRV_BUNDLE_SYSTEM_ROOT, info->bundle);
        if(n < 0 || (size_t)n >= sizeof(released_path)) return SRV_ERR_INVAL;
        bundle_path=released_path;
    }
    const char *program=info?info->program:NULL,*role=info?info->role:"",*root="";
    if(*bundle_path) {
        enum srv_bundle_result result=bundle_path[0]=='/'?srv_bundle_open(bundle_path,&bundle):
            (srv_profile_has_store(profile)?srv_bundle_find_profile(profile->home,bundle_path,&bundle):SRV_BUNDLE_INVALID);
        if(result==SRV_BUNDLE_OK) {
            for (unsigned i = 0; i < TOOLKIT_COUNT; ++i)
                if (!strcmp(bundle.root, toolkit_apps[i].root) && !toolkit_matches(&toolkit_apps[i], &bundle))
                    return SRV_ERR_INVAL;
            unsigned released=released_bundle_application(bundle.root);
            if(released && strcmp(bundle.id,desk_application_info(released)->key))
                return SRV_ERR_INVAL;
            if(explicit_bundle && *path && !srv_bundle_accepts_document(&bundle,path))return SRV_ERR_INVAL;
            *application=(int)released;
            program=bundle.executable;role="";root=bundle.root;
        } else if(explicit_bundle || result!=SRV_BUNDLE_MISSING) {
            desk_log("desktop-bundle: refused path=%s reason=%s\n",bundle_path,srv_bundle_error(result));
            if(result==SRV_BUNDLE_INVALID && explicit_bundle && bundle_path[0]!='/')return SRV_ERR_NOEXEC;
            return result==SRV_BUNDLE_IO?SRV_ERR_IO:SRV_ERR_INVAL;
        }
    }
    if(!program)return SRV_ERR_INVAL;
    /* Check even for bundles that do not consume the startup tag. */
    if(identity.device || identity.inode) {
        struct srv_stat current;
        if(!desk_identity_valid(identity) || *path!='/' || srv_stat(path,&current) ||
           current.device!=identity.device || current.inode!=identity.inode)return SRV_ERR_NOENT;
    }
    long pid=owner && owner->pid?desk_launch_owner_launch_bundle(owner,program,role,path,root,profile,identity):
        desk_launch_exec(program,role,path,root,profile,identity);
    if(pid>0 && *root)desk_log("desktop-bundle: launched id=%s root=%s\n",bundle.id,root);
    return pid;
}

static long desktop_launch_application(struct desk_launch_owner *owner,int *application,
                                       const char *path,const char *bundle_path,
                                       const struct srv_profile_session *profile,struct desk_file_identity identity) {
    int lock = srv_profile_has_store(profile) ? srv_bundle_launch_lock(profile->home, bundle_path) : SRV_BUNDLE_NO_LOCK;
    if (lock == SRV_BUNDLE_LOCK_ERROR) return SRV_ERR_IO;
    long pid = desktop_launch_application_unlocked(owner, application, path, bundle_path, profile,identity);
    if (pid == SRV_ERR_NOEXEC && lock >= 0 && srv_package_recover_launch(profile->home, bundle_path, lock))
        desk_log("desktop-bundle: restored previous release of %s after launch failure\n", bundle_path);
    if (lock >= 0) close(lock);
    return pid;
}

#endif
