#include <srvros/sys.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <spawn.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static int failures;
#define CHECK(expr, label) do { if (!(expr)) { \
    printf("namespace: FAIL %s\n", label); failures++; \
} } while (0)

static int same_inode(const char *a, const char *b) {
    struct stat x, y;
    return !stat(a, &x) && !stat(b, &y) && x.st_dev == y.st_dev && x.st_ino && x.st_ino == y.st_ino;
}

static void namespace_path_limits(void) {
    char base[PATH_MAX],path[PATH_MAX],raw[PATH_MAX],listed[PATH_MAX];
    snprintf(base,sizeof(base),"/home/.namespace-long-%ld",(long)getpid());
    if(mkdir(base,0700)) { CHECK(0,"long-base");return; }
    for(unsigned i=0;i<4;i++) {
        size_t n=strlen(base);base[n++]='/';memset(base+n,'a'+i,200);base[n+200]=0;
        if(mkdir(base,0700)) { CHECK(0,"long-parent");return; }
    }
    size_t prefix=strlen(base);memcpy(path,base,prefix);path[prefix++]='/';
    /* /home adds four bytes when translated to /fat/home. */
    memset(path+prefix,'z',PATH_MAX-5-prefix);path[PATH_MAX-5]=0;
    snprintf(raw,sizeof(raw),"/fat%s",path);
    CHECK(strlen(raw)==PATH_MAX-1,"long-backing-limit");
    int fd=open(path,O_CREAT|O_EXCL|O_RDWR,0600);
    CHECK(fd>=0,"long-create");
    if(fd>=0) {
        CHECK(write(fd,"long",4)==4 && !fsync(fd),"long-write");
        CHECK(!close(fd),"long-close");
        CHECK(same_inode(path,raw),"long-alias-identity");
        int found=0;
        for(uint64_t i=0;i<200000;i++) {
            uint64_t size;long result=srv_list(i,listed,sizeof(listed),&size);
            if(result<=0) break;
            if(!strcmp(listed,path)) { found=1;break; }
        }
        CHECK(found,"long-list");
        CHECK(!unlink(raw),"long-unlink");
    }
    memset(path+PATH_MAX-5,'z',4);path[PATH_MAX-1]=0;
    struct stat st;
    errno=0;CHECK(open(path,O_RDONLY)<0 && errno==ENAMETOOLONG,"expanded-open-limit");
    errno=0;CHECK(stat(path,&st)<0 && errno==ENAMETOOLONG,"expanded-stat-limit");
    errno=0;CHECK(mkdir(path,0700)<0 && errno==ENAMETOOLONG,"expanded-mkdir-limit");
    errno=0;CHECK(chdir(path)<0 && errno==ENAMETOOLONG,"expanded-chdir-limit");
    for(unsigned i=0;i<4;i++) { CHECK(!rmdir(base),"long-rmdir");*strrchr(base,'/')=0; }
    CHECK(!rmdir(base),"long-base-remove");
}

int namespace_test(void) {
    failures = 0;
    namespace_path_limits();
    struct srv_stat raw = {.abi_version=SRV_ABI_VERSION, .struct_size=sizeof(raw)};
    struct stat st = {0};
    CHECK(same_inode("/bin/true", "/usr/bin/true"), "bin-usr-identity");
    CHECK(same_inode("/bin/true", "/fat/bin/true"), "bin-fat-identity");
    CHECK(!srv_syscall2(SYS_STAT, (long)"/bin/true", (long)&raw) &&
        !stat("/fat/bin/true", &st) && raw.inode == (uint64_t)st.st_ino,
        "raw-stat-identity");
    CHECK(raw.device == st.st_dev && raw.device > 1, "raw-device-identity");

    /* A pre-device binary reuses its original buffer for each operation.
     * The adjacent word must never be overwritten or advertised as space. */
    const size_t legacy = offsetof(struct srv_stat, device);
    const uint64_t guard = UINT64_C(0x123456789abcdef0);
    struct srv_stat old = {.abi_version=SRV_ABI_VERSION, .struct_size=legacy, .device=guard};
    int old_fd = open("/bin/true", O_RDONLY);
    CHECK(old_fd >= 0 && !srv_syscall2(SYS_STAT, (long)"/bin/true", (long)&old) &&
        old.struct_size == legacy && old.device == guard && old.inode == raw.inode &&
        !srv_syscall2(SYS_FSTAT, old_fd, (long)&old) && old.struct_size == legacy &&
        old.device == guard && old.inode == raw.inode &&
        !srv_path_context(SRV_PATH_LSTAT, "/bin/true", (char *)&old, legacy) &&
        old.struct_size == legacy && old.device == guard, "legacy-stat-buffer");
    if (old_fd >= 0) close(old_fd);

    char original[160], cwd[160];
    int saved = getcwd(original, sizeof(original)) != NULL;
    CHECK(saved, "getcwd-initial");
    CHECK(!chdir("/bin") && getcwd(cwd,sizeof(cwd)) && !strcmp(cwd,"/bin"), "cwd-bin");
    CHECK(!chdir("..") && getcwd(cwd,sizeof(cwd)) && !strcmp(cwd,"/"), "cwd-parent");
    CHECK(!chdir("/usr/bin/..") && getcwd(cwd,sizeof(cwd)) && !strcmp(cwd,"/usr"), "cwd-usr");
    errno=0;
    CHECK(chdir("/bin/true/..") < 0 && errno == ENOTDIR, "file-dotdot");
    if (saved) CHECK(!chdir(original), "cwd-restore");

    DIR *dir=opendir("/");
    int seen[6]={0};
    const char *names[]={"bin","usr","var","home","fat","work"};
    CHECK(dir != NULL, "root-open");
    if (dir) {
        struct dirent *entry;
        while ((entry=readdir(dir)) != NULL) {
            for (unsigned i=0;i<6;i++) if (!strcmp(entry->d_name,names[i])) seen[i]++;
        }
        CHECK(!closedir(dir), "root-close");
        for (unsigned i=0;i<5;i++) CHECK(seen[i]==1, names[i]);
        if (!stat("/work",&st)) CHECK(seen[5]==1, "work-root-entry");
    }
    int listed_bin=0, listed_usr=0;
    for (uint64_t i=0;i<200000 && !(listed_bin && listed_usr);i++) {
        char path[160];uint64_t size;
        long result=srv_list(i,path,sizeof(path),&size);
        if (result<=0) break;
        if (!strcmp(path,"/bin/true")) listed_bin=1;
        if (!strcmp(path,"/usr/bin/true")) listed_usr=1;
    }
    CHECK(listed_bin && listed_usr, "raw-list-projections");

    char base[160], public_path[160], raw_path[160], moved_path[160], data[8]={0};
    long pid=(long)getpid();
    snprintf(base,sizeof(base),"/home/.namespace-test-%ld",pid);
    snprintf(public_path,sizeof(public_path),"/home/.namespace-test-%ld/file",pid);
    snprintf(raw_path,sizeof(raw_path),"/fat/home/.namespace-test-%ld/file",pid);
    snprintf(moved_path,sizeof(moved_path),"/usr/home/.namespace-test-%ld/moved",pid);
    int made = mkdir(base,0700) == 0;
    CHECK(made, "mkdir-fixture");
    DIR *held = made ? opendir(base) : NULL;
    CHECK(!made || held, "open-directory-guard");
    if (held) {
        /* Empty directories may be removed with a stream open. The old
         * descriptor must stay detached when the pathname is reused. */
        CHECK(!rmdir(base), "remove-open-directory");
        CHECK(stat(base,&st)<0 && errno==ENOENT, "removed-directory-gone");
        CHECK(!mkdir(base,0700), "recreate-directory");
        CHECK(!fstat(dirfd(held),&st) && !st.st_nlink, "removed-directory-stat");
        CHECK(fchdir(dirfd(held))<0 && errno==ENOENT, "removed-directory-detached");
        CHECK(!closedir(held), "close-directory-guard");
    }
    int fd=made ? open(public_path,O_CREAT|O_EXCL|O_RDWR,0600) : -1;
    CHECK(fd>=0, "create");
    if (fd>=0) {
        CHECK(write(fd,"view",4)==4, "write");
        int reader=open(raw_path,O_RDONLY);
        CHECK(reader>=0, "open-dirty-alias");
        if (reader>=0) {
            CHECK(read(reader,data,4)==4 && !memcmp(data,"view",4), "read-dirty-alias");
            CHECK(!close(reader), "close-dirty-alias");
        }
        char native_path[160];
        snprintf(native_path,sizeof(native_path),"/usr/home/.namespace-test-%ld/file",pid);
        CHECK(srv_syscall3(SYS_FS_WRITE,(long)native_path,(long)"x",1)==SRV_ERR_AGAIN,
            "native-write-open-guard");
        CHECK(same_inode(public_path,raw_path), "created-identity");
        int duplicate=open(raw_path,O_CREAT|O_EXCL|O_WRONLY,0600);
        CHECK(duplicate<0 && errno==EEXIST, "exclusive-alias");
        if (duplicate>=0) close(duplicate);
        CHECK(!close(fd), "close");
        fd=open(raw_path,O_RDONLY);
        CHECK(fd>=0, "open-raw");
        if (fd>=0) {
            CHECK(read(fd,data,4)==4 && !memcmp(data,"view",4), "read-raw");
            CHECK(!close(fd), "close-raw");
        }
        CHECK(!chmod(raw_path,0640) && !stat(public_path,&st) &&
            (st.st_mode & 0777)==0640, "chmod-alias");
        CHECK(!rename(public_path,moved_path), "rename-alias");
        CHECK(same_inode(moved_path,raw_path)==0, "rename-old-gone");
        CHECK(!unlink(moved_path), "unlink-alias");
        CHECK(stat(raw_path,&st)<0 && errno==ENOENT, "unlink-visible");
    }

    if (made) {
        int dirfd=open(base,O_RDONLY|O_DIRECTORY);
        CHECK(dirfd>=0, "openat-directory");
        if (dirfd>=0) {
            int at=openat(dirfd,"relative",O_CREAT|O_EXCL|O_RDWR,0600);
            CHECK(at>=0, "openat-create");
            if (at>=0) CHECK(!close(at), "openat-close");
            CHECK(!fchdir(dirfd) && getcwd(cwd,sizeof(cwd)) && !strcmp(cwd,base), "fchdir-logical");
            if (saved) CHECK(!chdir(original), "fchdir-restore");
            CHECK(!close(dirfd), "closeat-directory");
            if (at>=0) {
                char relative[160];
                snprintf(relative,sizeof(relative),"/usr/home/.namespace-test-%ld/relative",pid);
                CHECK(!unlink(relative), "openat-unlink");
            }
        }
        CHECK(!rmdir(base), "rmdir-fixture");
    }
    errno=0;
    CHECK(rmdir("/home")<0 && errno==EBUSY, "protect-home-rmdir");
    char forbidden[160];
    snprintf(forbidden,sizeof(forbidden),"/fat/.namespace-forbidden-%ld",pid);
    errno=0;
    CHECK(rename("/home",forbidden)<0 && errno==EBUSY, "protect-home-rename");

    if (!stat("/work",&st)) {
        char work[160], fat[160], home[160];
        snprintf(work,sizeof(work),"/work/.namespace-isolation-%ld",pid);
        snprintf(fat,sizeof(fat),"/fat/.namespace-isolation-%ld",pid);
        snprintf(home,sizeof(home),"/home/.namespace-isolation-%ld",pid);
        int workfd=open(work,O_CREAT|O_EXCL|O_RDWR,0600);
        CHECK(workfd>=0, "work-create");
        if (workfd>=0) {
            CHECK(write(workfd,"work",4)==4 && lseek(workfd,0,SEEK_SET)==0 &&
                read(workfd,data,4)==4 && !memcmp(data,"work",4), "work-read-write");
            CHECK(!close(workfd), "work-close");
            CHECK(stat(fat,&st)<0 && errno==ENOENT, "work-not-fat");
            CHECK(stat(home,&st)<0 && errno==ENOENT, "work-not-home");
            CHECK(!unlink(work), "work-unlink");
        }
    }

    char *args[]={"true",NULL};pid_t child;int status;
    int spawn_error=posix_spawn(&child,"/bin/true",NULL,NULL,args,environ);
    CHECK(!spawn_error, "spawn-bin");
    if (!spawn_error) CHECK(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status), "spawn-status");
    if (failures) printf("namespace: FAIL count=%d\n",failures);
    else puts("namespace: PASS");
    return failures ? 1 : 0;
}

/* These fixed markers are created exclusively on disposable test volumes.
 * Never overwrite a pre-existing marker or delete one with unexpected data. */
static int persistence_save_one(const char *path,const char *value) {
    int fd=open(path,O_CREAT|O_EXCL|O_WRONLY,0600);
    if (fd<0) return 0;
    size_t length=strlen(value);
    int ok=write(fd,value,length)==(ssize_t)length && fsync(fd)==0;
    if (close(fd)) ok=0;
    return ok;
}
static int persistence_verify_one(const char *path,const char *value) {
    char buffer[32];size_t length=strlen(value);
    int fd=open(path,O_RDONLY);
    if(fd<0) return 0;
    ssize_t n=read(fd,buffer,sizeof(buffer));
    int ok=n==(ssize_t)length && !memcmp(buffer,value,length);
    if(close(fd)) ok=0;
    return ok;
}
static int remove_workspace_marker(void) {
    const char *path = "/work/.namespace-persist";
    struct stat named, link, held;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    int ok = !stat(path, &named) && !lstat(path, &link) && !fstat(fd, &held) &&
        named.st_ino && named.st_ino == link.st_ino && named.st_ino == held.st_ino &&
        named.st_dev == link.st_dev && named.st_dev == held.st_dev &&
        !unlink(path) && !fstat(fd, &held) && !held.st_nlink &&
        named.st_dev == held.st_dev && named.st_ino == held.st_ino;
    return close(fd) == 0 && ok;
}

int namespace_test_persistence(int verify) {
    failures=0;
    struct stat system, work_root;
    CHECK(!stat("/fat", &system) && !stat("/work", &work_root) &&
        system.st_dev > 1 && work_root.st_dev > 1 && system.st_dev != work_root.st_dev,
        "distinct-volume-devices");
    if (!verify) {
        CHECK(persistence_save_one("/home/.namespace-persist","namespace-home-v1"), "persist-save-home");
        CHECK(persistence_save_one("/work/.namespace-persist","namespace-work-v1"), "persist-save-work");
    } else {
        int home=persistence_verify_one("/home/.namespace-persist","namespace-home-v1");
        int fat=persistence_verify_one("/fat/home/.namespace-persist","namespace-home-v1");
        int usr=persistence_verify_one("/usr/home/.namespace-persist","namespace-home-v1");
        int work=persistence_verify_one("/work/.namespace-persist","namespace-work-v1");
        CHECK(home && fat && usr && same_inode("/home/.namespace-persist","/fat/home/.namespace-persist"), "persist-home-aliases");
        CHECK(work, "persist-work");
        if (home && fat && usr) CHECK(!unlink("/home/.namespace-persist"), "persist-clean-home");
        if (work) CHECK(remove_workspace_marker(), "persist-open-unlink-identity");
    }
    if (failures) printf("namespace-persistence: FAIL count=%d\n",failures);
    else printf("namespace-persistence: %s PASS\n",verify?"reopen":"save");
    return failures?1:0;
}

/* Disposable installed-root fixture only. Control lives on the system volume,
 * so waiting does not accidentally add another /work reference. */
int namespace_workspace_hold(const char *mode) {
    const char *file="/work/.namespace-lifecycle";
    const char *release="/home/.namespace-lifecycle-release";
    int fd=-1,ok=1;
    struct stat st;
    if(!stat(release,&st)) return 1;
    if(!strcmp(mode,"file")) {
        fd=open(file,O_CREAT|O_EXCL|O_RDWR,0600);
        if(fd<0 || write(fd,"workspace-lifecycle-v1",sizeof("workspace-lifecycle-v1")-1)!=(ssize_t)(sizeof("workspace-lifecycle-v1")-1)) return 1;
    } else if(!strcmp(mode,"directory")) {
        fd=open("/work",O_RDONLY|O_DIRECTORY);
        if(fd<0) return 1;
    } else if(!strcmp(mode,"cwd")) {
        if(chdir("/work")) return 1;
    } else return 1;
    printf("workspace-lifecycle: %s READY\n",mode);
    unsigned i;
    for(i=0;i<1200;i++) {
        if(!stat(release,&st)) break;
        usleep(50000);
    }
    if(i==1200) ok=0;
    if(!same_inode("/bin/true","/fat/bin/true") ||
       !same_inode("/home","/fat/home") || !same_inode("/usr/home","/home")) ok=0;
    if(!strcmp(mode,"file") && fsync(fd)) ok=0;
    if(fd>=0 && close(fd)) ok=0;
    if(!strcmp(mode,"cwd") && chdir("/")) ok=0;
    if(i<1200 && unlink(release)) ok=0;
    printf("workspace-lifecycle: %s %s\n",mode,ok?"RELEASED":"FAIL");
    return ok?0:1;
}
int namespace_workspace_launch(const char *mode) {
    char option[80];
    snprintf(option,sizeof(option),"--workspace-hold-%s",mode);
    char *argv[]={"sysabi",option,NULL};
    struct srv_exec_request request={.path="/bin/sysabi",.argv=argv,.envp=environ,
        .flags=SRV_EXEC_BACKGROUND,.stdin_fd=-1,.stdout_fd=-1,.stderr_fd=-1};
    return srv_exec(&request)>0?0:1;
}
int namespace_workspace_verify(int system_only) {
    failures=0;
    if(!system_only) CHECK(persistence_verify_one("/work/.namespace-lifecycle","workspace-lifecycle-v1"),"lifecycle-persist");
    CHECK(same_inode("/home","/fat/home") && same_inode("/usr/home","/home") &&
          same_inode("/bin/true","/fat/bin/true"),"lifecycle-system-aliases");
    struct stat st;
    CHECK(stat("/fat/.namespace-lifecycle",&st)<0 && errno==ENOENT,"lifecycle-work-isolation");
    printf("workspace-lifecycle: verify %s\n",failures?"FAIL":"PASS");
    return failures?1:0;
}
