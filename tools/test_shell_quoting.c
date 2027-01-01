#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <unistd.h>
extern char **environ;
#ifdef LINE_MAX
#undef LINE_MAX
#endif
#define main srvros_shell_main
#include "../userspace/sh/sh.c"
#undef main

static unsigned checks, failures;
static unsigned error_writes;
long srv_write(int fd, const void *buffer, size_t length) {
    (void)fd; (void)buffer; error_writes++; return (long)length;
}
static void check(int ok, const char *name) {
    checks++;
    if (!ok) { fprintf(stderr, "FAIL %s\n", name); failures++; }
}

/* Quoted tokens must never ask the filesystem for wildcard matches. */
long srv_list(uint64_t index, char *path, size_t capacity, uint64_t *size) {
    (void)index; (void)path; (void)capacity; (void)size;
    check(0, "unexpected glob lookup"); return 0;
}
long srv_open(const char *path) { (void)path; check(0, "unexpected open"); return -1; }
long srv_open_mode(const char *path, uint64_t flags) {
    (void)flags; return srv_open(path);
}
long srv_close(int fd) { (void)fd; check(0, "unexpected close"); return -1; }
int linenoiseHistorySetMaxLen(int len) { (void)len; return 1; }
static char redirected[ARG_EXPANDED_MAX+1];
long srv_fs_write(const char *path, const void *buffer, size_t length) {
    if (strcmp(path,"message.h") || length >= sizeof(redirected)) return -1;
    memcpy(redirected,buffer,length);
    redirected[length]=0;
    return (long)length;
}
long srv_fs_append(const char *path, const void *buffer, size_t length) {
    (void)path; (void)buffer; (void)length; check(0, "unexpected append"); return -1;
}

static void words(void) {
    const struct { const char *input, *expected; } cases[] = {
        {"'left\\nright'", "left\\nright"},
        {"\"left\\nright\"", "left\\nright"},
        {"'two\\\\slashes'", "two\\\\slashes"},
        {"\"one\\\\slash\"", "one\\slash"},
        {"'tail\\'", "tail\\"},
        {"'a\\'b", "a\\b"},
        {"\"a\\'b\"", "a\\'b"},
        {"'\\$HOME'", "\\$HOME"},
        {"\"\\$HOME\"", "$HOME"},
        {"\"a\\\"b\"", "a\"b"},
        {"\"\\`\"", "`"},
        {"\"a\\ b\"", "a\\ b"},
        {"two\\ words", "two words"},
        {"a\\|b", "a|b"},
        {"a\\>b", "a>b"},
        {"a\\;b", "a;b"},
        {"''", ""}, {"\"\"", ""},
        {"'a b'\"c d\"", "a bc d"},
    };
    for (size_t i=0; i<sizeof(cases)/sizeof(cases[0]); i++) {
        char text[256], *argv[4]; strcpy(text,cases[i].input);
        int count=split_words(text,argv,4);
        check(count==1 && !strcmp(argv[0],cases[i].expected),cases[i].input);
    }
    char multiple[]="'' 'tail\\' \"two words\"", *argv[3];
    check(split_words(multiple,argv,3)==3 && !*argv[0] &&
          !strcmp(argv[1],"tail\\") && !strcmp(argv[2],"two words"),"argument boundaries");
    char capacity[]="one two";
    check(split_words(capacity,argv,1)==-1,"argument capacity refusal");
}

static void scans(void) {
    char pipeline[]="printf '%s' 'tail\\' | cat", *segments[3];
    check(split_pipeline_segments(pipeline,segments,3)==2,"pipeline after literal backslash");
    char escaped_pipe[]="printf '%s' a\\|b";
    check(split_pipeline_segments(escaped_pipe,segments,3)==1,"escaped pipe stays an argument");
    char path[160];
    char source[]="'space \\name' rest";
    char *end=copy_redirection_path(source,path,sizeof(path));
    check(!strcmp(path,"space \\name") && !strcmp(end," rest"),"single quoted redirection path");
    char double_path[]="\"space \\name\" rest";
    end=copy_redirection_path(double_path,path,sizeof(path));
    check(!strcmp(path,"space \\name") && !strcmp(end," rest"),"double quoted redirection path");
    struct command_redirection redirection;
    char redirected[]=" 'tail\\' > 'space \\name'";
    split_redirections(redirected,&redirection);
    check(redirection.stdout_set && !strcmp(redirection.stdout_path,"space \\name") &&
          !strcmp(redirected," 'tail\\' "),"redirection following closing quote");
    char escaped_redirect[]=" a\\>b a\\<b";
    split_redirections(escaped_redirect,&redirection);
    check(!redirection.stdout_set && !redirection.stdin_set &&
          !strcmp(escaped_redirect," a\\>b a\\<b"),"escaped redirection operators");
    char command[]="'tail\\' argument";
    check(!strcmp(skip_command_word(command,NULL)," argument"),"assignment word boundary");
    const char *sub="$(echo 'tail\\') rest";
    check(find_command_substitution_end(sub,0)==strlen("$(echo 'tail\\')")-1,"substitution boundary");
    const char *completion="echo 'tail\\'; cat";
    check(token_is_command_position(completion,strlen(completion)-3),"completion command boundary");
    check(text_contains_heredoc("echo 'tail\\'; cat <<END"),"heredoc boundary");
    struct if_parts ip; struct for_parts fp; struct while_parts wp; struct case_parts cp;
    check(find_if_parts("if test 'tail\\'; then echo yes; fi",&ip),"if quote boundary");
    check(find_for_parts("for p in 'tail\\'; do echo yes; done",&fp),"for quote boundary");
    check(find_while_parts("while test 'tail\\'; do echo yes; done",&wp),"while quote boundary");
    check(find_case_parts("case 'tail\\' in 'tail\\') echo yes;; esac",&cp),"case quote boundary");
    size_t begin, finish, next;
    check(find_group_parts("{ echo 'tail\\'; }",&begin,&finish,&next),"group quote boundary");
    char name[32], body[256];
    check(find_function_definition("f() { echo 'tail\\'; }",name,sizeof(name),body,sizeof(body)),"function quote boundary");
    check(find_case_arm_end("'tail\\') echo yes;;",0,&begin,&finish,&next),"case arm quote boundary");
    char expanded[256];
    expand_globs("'tail\\' '*.c'","/fat",expanded,sizeof(expanded));
    check(!strcmp(expanded,"'tail\\' '*.c'"),"glob scan preserves quoted token boundaries");
}

static void expansions(void) {
    const char *values[]={"tail\\", "two\\\\slashes", "a\"b\\c", "\\$HOME", "", "two words"};
    for (size_t i=0;i<sizeof(values)/sizeof(values[0]);i++) {
        char text[256]="\"", *argv[2];size_t length=1;
        int ok=append_expansion_text(text,sizeof(text),&length,values[i],'"',0);
        append_char(text,sizeof(text),&length,'"');
        check(ok && split_words(text,argv,2)==1 && !strcmp(argv[0],values[i]),
              "expanded quoted data survives decoding");
    }
    const char *unquoted[]={"tail\\", "a\"b\\c", "a'b", "\\$HOME"};
    for (size_t i=0;i<sizeof(unquoted)/sizeof(unquoted[0]);i++) {
        char text[256]="", *argv[2];size_t length=0;
        int ok=append_expansion_text(text,sizeof(text),&length,unquoted[i],0,0);
        check(ok && split_words(text,argv,2)==1 && !strcmp(argv[0],unquoted[i]),
              "expanded unquoted data survives decoding");
        length=0;
        check(append_expansion_text(text,sizeof(text),&length,unquoted[i],'"',1) &&
              !strcmp(text,unquoted[i]),"parameter word retains raw value for assignment");
    }
    char guarded[5]={'x','x','x','x','!'};
    size_t length=0;error_writes=0;
    check(append_expansion_text(guarded,3,&length,"\\",'"',0) &&
          length==2 && !strcmp(guarded,"\\\\"),"escaped value exact capacity");
    length=0;guarded[0]=0;
    check(!append_expansion_text(guarded,2,&length,"\\",'"',0) &&
          !length && !guarded[0] && guarded[4]=='!' && error_writes,
          "refuse incomplete escape without writing beyond capacity");
}

long srv_stat(const char *path,struct srv_stat *info) {
    if(!strcmp(path,"/work/doc")) *info=(struct srv_stat){.device=3,.inode=42};
    else if(!strcmp(path,"/home/doc") || !strcmp(path,"/fat/home/doc"))
        *info=(struct srv_stat){.device=2,.inode=42};
    else if(!strcmp(path,"/first/report")) *info=(struct srv_stat){.mode=0644};
    else if(!strcmp(path,"/dir/report")) *info=(struct srv_stat){.type=1,.mode=0755};
    else if(!strcmp(path,"/project/node_modules/.bin/report")) *info=(struct srv_stat){.mode=0755};
    else return -1;
    return 0;
}

static void inherited_search_path(void) {
    /* npm passes a search path longer than a shell input line. */
    char search[CLI_PATH_MAX + 32];
    memset(search, 'a', sizeof(search));
    search[0] = '/';
    strcpy(search + LINE_MAX + 8, ":/fat/bin");
    set_path_list(search);
    check(path_count == 2 && strlen(path_entries[0]) == LINE_MAX + 8 &&
          !strcmp(path_entries[1], "/fat/bin"), "preserve inherited PATH tail");
    memset(search, 'b', CLI_PATH_MAX);
    strcpy(search + CLI_PATH_MAX, ":/fat/bin");
    set_path_list(search);
    check(path_count == 1 && !strcmp(path_entries[0], "/fat/bin"),
          "skip overlong PATH components without truncation");
    char found[CLI_PATH_MAX];
    int quoted;
    char command[] = "\"report\" 'west branch'";
    char *tail = take_command_word(command,&quoted);
    check(quoted && !strcmp(command,"report") && !strcmp(tail,"'west branch'"),
          "remove command quotes without consuming npm arguments");
    char by_path[] = "'/a b'/my\\ tool";
    tail = take_command_word(by_path,&quoted);
    check(quoted && !*tail && !strcmp(by_path,"/a b/my tool"),"quoted executable path without args");
    char plain[] = "report 'data'";
    tail = take_command_word(plain,&quoted);
    check(!quoted && !strcmp(plain,"report") && !strcmp(tail,"'data'"),"plain command with quoted argument");
    set_path_list("/first:/dir:/project/node_modules/.bin");
    check(resolve_command(found,sizeof(found),"report") &&
          !strcmp(found,"/project/node_modules/.bin/report"),"find executable after non-executable and directory");
    set_path_list("/first:/dir");
    check(resolve_command(found,sizeof(found),"report") &&
          !strcmp(found,"/first/report"),"retain denied candidate for exit 126");
    check(!resolve_command(found,sizeof(found),"missing"),"missing command returns 127");
    set_path_list("/fat/bin:/:/fat");
}

static unsigned exec_calls;
long srv_exec(const struct srv_exec_request *request) {
    exec_calls++;
    if (request->flags & SRV_EXEC_REPLACE) {
        check(!strcmp(request->path, "/build/my cc") && !strcmp(request->argv[0], request->path),
              "exec decodes command name once");
        check(!strcmp(request->argv[1], "two words") && !request->argv[2], "exec argument boundaries");
        return -1;
    }
    check(!strcmp(request->argv[0], "/fat/bin/cc"), "command name");
    for (size_t i=1; i<SRV_EXEC_ARGS_MAX; ++i)
        check(request->argv[i] && !strcmp(request->argv[i], "x"), "command argument");
    check(!request->argv[SRV_EXEC_ARGS_MAX], "argument vector terminator");
    return 42;
}

static void command_words(void) {
    int quoted;
    char plain[]="cc 'a b'", escaped[]="my\\ cc   -o hello", builtin[]="e\"ch\"o ok";
    char *args=take_command_word(plain,&quoted);
    check(args && !quoted && !strcmp(plain,"cc") && !strcmp(args,"'a b'"),"unquoted command");
    args=take_command_word(escaped,&quoted);
    check(args && quoted && !strcmp(escaped,"my cc") && !strcmp(args,"-o hello"),"escaped command");
    args=take_command_word(builtin,&quoted);
    check(args && quoted && is_builtin(builtin) && !strcmp(args,"ok"),"partially quoted builtin");
    char bad[]="'unclosed", empty[]="\"\" x";
    check(!take_command_word(bad,NULL) && !take_command_word(empty,NULL),"invalid command names");

    char name[32], value[128];
    check(!parse_assignment_token("'a=b'",name,sizeof(name),value,sizeof(value)),
          "quoted command is not an assignment");
    check(parse_assignment_token("CC='/build/my cc'",name,sizeof(name),value,sizeof(value)) &&
          !strcmp(value,"/build/my cc"),"quoted assignment value");
    check(!export_command("TEST_NINJA=\"/build/my samu\"") &&
          !strcmp(getenv("TEST_NINJA"),"/build/my samu"),"export decodes quoted executable path");
    char expanded[128]="\"";
    size_t length=1;
    check(append_expansion_text(expanded,sizeof(expanded),&length,getenv("TEST_NINJA"),'"',0),
          "expand executable name");
    strcat(expanded,"\" -C out");
    args=take_command_word(expanded,&quoted);
    check(args && quoted && !strcmp(expanded,"/build/my samu") && !strcmp(args,"-C out"),
          "quoted executable from environment");
    check(!echo_text("'#define MESSAGE \"MUON_BUILD_OK\"'","message.h",0) &&
          !strcmp(redirected,"#define MESSAGE \"MUON_BUILD_OK\"\n"),"echo quoted C literal");
    check(!echo_text("'' 'a\\b' \"two words\" \\\"","message.h",0) &&
          !strcmp(redirected," a\\b two words \"\n"),"echo uses external command quote rules");
    char full[ARG_EXPANDED_MAX];
    for (size_t i=0;i<sizeof(full)-1;i++) full[i]=i%2?' ':'x';
    full[sizeof(full)-1]=0;
    check(!echo_text(full,"message.h",0) && !memcmp(redirected,full,sizeof(full)-1) &&
          redirected[sizeof(full)-1]=='\n',"echo entire expanded line");

    char pipeline[]="'/build/pipe|name' 'a b' | \"/fat/bin/cat\" > 'out file'";
    char *segments[2], path[CLI_PATH_MAX];
    struct command_redirection redirection;
    check(split_pipeline_segments(pipeline,segments,2)==2,"quoted command pipeline boundary");
    check(prepare_external_command(segments[0],path,sizeof(path),&args,&redirection,1) &&
          !strcmp(path,"/build/pipe|name") && !strcmp(args,"'a b'"),"quoted pipeline producer");
    check(prepare_external_command(segments[1],path,sizeof(path),&args,&redirection,1) &&
          !strcmp(path,"/fat/bin/cat") && !*args && !strcmp(redirection.stdout_path,"out file"),
          "quoted pipeline consumer with output");

    int lookup=0, verbose=0;
    char through[]="-p -- '/build/my cc' 'x | y' 'z > q' ''";
    char *line=command_options(through,&lookup,&verbose);
    check(line && !lookup && !strcmp(line,"'/build/my cc' 'x | y' 'z > q' ''"),
          "command preserves shell quoting and empty arguments");
    char identify[]="-V '/build/my cc'";
    line=command_options(identify,&lookup,&verbose);
    check(line && lookup && verbose && !command_lookup(line,verbose),"command lookup preserves path");
    init_redirection(&redirection);
    check(exec_replace_command("'/build/my cc' 'two words'",&redirection)==126 && exec_calls==2,
          "exec attempted with quoted path");
}

static void argument_limit(void) {
    char input[2*SRV_EXEC_ARGS_MAX+1]="";
    for (unsigned i=1; i<SRV_EXEC_ARGS_MAX; ++i) strcat(input,"x ");
    check(exec_external_command("/fat/bin/cc",input,0,-1,-1,-1,0,0)==42, "full argument vector");
    strcat(input, "x");
    check(exec_external_command("/fat/bin/cc",input,0,-1,-1,-1,0,0)<0 && exec_calls==1,
          "excess arguments rejected before launch");
}

int main(void) {
    /* Exercise the native exec stub independently of the host UID. */
    shell_interactive = 1;
    setenv("PATH", "/build/portkit-bin:/fat/bin:/", 1);
    initialize_path();
    check(path_count == 3 && !strcmp(path_entries[0], "/build/portkit-bin") &&
          !strcmp(path_entries[1], "/fat/bin") && !strcmp(path_entries[2], "/"),
          "inherited PATH controls initial command lookup");
    unsetenv("PATH");
    initialize_path();
    check(path_count == 3 && !strcmp(path_entries[0], "/fat/bin") &&
          !strcmp(path_entries[2], "/fat") && !strcmp(getenv("PATH"), "/fat/bin:/:/fat"),
          "missing PATH supplies the shell default");
    char *identity[]={"/home/doc","-ef","/fat/home/doc"};
    check(!test_eval_simple(3,identity), "same mounted file through aliases");
    identity[2]="/work/doc";
    check(test_eval_simple(3,identity)==1, "same inode on different devices");
    inherited_search_path();
    argument_limit();
    words(); scans(); expansions(); command_words();
    printf("shell-quoting: %s %u checks, %u failures\n",failures?"FAIL":"PASS",checks,failures);
    return failures!=0;
}
