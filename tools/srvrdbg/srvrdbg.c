/* Cooperative debugger for single-threaded, instrumented C programs. */
#include "srvrdbg.h"
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_FRAMES = 64, MAX_BREAKS = 16, COMMAND = 256 };
struct frame {
    const char *file, *function;
    int line;
};
struct breakpoint {
    char name[COMMAND]; /* Function when line is zero, otherwise file. */
    int line;
    char variable[COMMAND];
    long long expected;
};
struct locals {
    const struct srvrdbg_value *values;
    unsigned count;
};

/* Only static file and function names survive a checkpoint. */
static struct frame stack[MAX_FRAMES];
static struct breakpoint breaks[MAX_BREAKS];
static int depth, detached;
static int stop_depth = MAX_FRAMES;

static const struct srvrdbg_value *lookup(struct locals vars, const char *name) {
    for (unsigned i = 0; i < vars.count; i++)
        if (!strcmp(name, vars.values[i].name)) return &vars.values[i];
    return NULL;
}

static void show(const struct srvrdbg_value *v) {
    if (!v) {
        puts("No such local at this checkpoint");
        return;
    }
    printf("%s = ", v->name);
    switch (v->type) {
    case SRVRDBG_SIGNED: printf("%lld", v->data.integer); break;
    case SRVRDBG_UNSIGNED: printf("%llu", v->data.natural); break;
    case SRVRDBG_REAL: printf("%g", v->data.real); break;
    case SRVRDBG_STRING:
        if (!v->data.text) {
            printf("NULL");
            break;
        }
        putchar('"');
        for (unsigned i = 0; i < 128; i++) {
            unsigned char c = v->data.text[i];
            if (!c) break;
            if (c < 32 || c >= 127) printf("\\x%02x", (unsigned)c);
            else {
                if (c == '"' || c == '\\') putchar('\\');
                putchar(c);
            }
            if (i == 127) printf("...");
        }
        putchar('"');
        break;
    }
    putchar('\n');
}

static int matches(const struct breakpoint *b, const struct frame *f,
                   int enter, struct locals vars) {
    if (!*b->name) return 0;
    if (b->line) {
        const char *base = strrchr(f->file, '/');
        if (f->line != b->line ||
            (strcmp(b->name, f->file) && (!base || strcmp(b->name, base + 1))))
            return 0;
    } else if (!enter || strcmp(b->name, f->function)) return 0;
    if (!*b->variable) return 1;
    const struct srvrdbg_value *v = lookup(vars, b->variable);
    if (!v) return 0;
    if (v->type == SRVRDBG_SIGNED) return v->data.integer == b->expected;
    return v->type == SRVRDBG_UNSIGNED && b->expected >= 0 &&
           v->data.natural == (unsigned long long)b->expected;
}

static void describe(int index) {
    const struct breakpoint *b = &breaks[index];
    printf("Breakpoint %d at %s", index + 1, b->name);
    if (b->line) printf(":%d", b->line);
    if (*b->variable) printf(" if %s == %lld", b->variable, b->expected);
    putchar('\n');
}

static int number(const char *text) {
    char *end;
    errno = 0;
    long n = strtol(text, &end, 10);
    return errno || *end || n < 1 || n > INT_MAX ? 0 : (int)n;
}

static void add_break(const struct frame *f, char **words, int count) {
    struct breakpoint b = {0};
    const char *name = words[1];
    char *colon = strrchr(words[1], ':');
    if (colon) {
        *colon = 0;
        b.line = number(colon + 1);
        if (!*name || !b.line) goto usage;
    } else if (*name >= '0' && *name <= '9') {
        b.line = number(name);
        if (!b.line || strlen(f->file) >= sizeof(b.name)) goto usage;
        name = f->file;
    }
    /* Tokens fit in COMMAND bytes, including the terminator. */
    strcpy(b.name, name);
    if (count == 6 && !strcmp(words[2], "if") && !strcmp(words[4], "==")) {
        char *end;
        errno = 0;
        b.expected = strtoll(words[5], &end, 10);
        if (errno || *end) goto usage;
        strcpy(b.variable, words[3]);
    } else if (count != 2) goto usage;
    for (int i = 0; i < MAX_BREAKS; i++) {
        if (*breaks[i].name) continue;
        breaks[i] = b;
        describe(i);
        return;
    }
    puts("Breakpoint table full");
    return;
usage:
    puts("Usage: break FUNCTION|FILE:LINE|LINE [if NAME == INTEGER]");
}

static void location(const struct frame *f) {
    printf("%s at %s:%d\n", f->function, f->file, f->line);
}

static void list_source(const struct frame *f) {
    FILE *src = fopen(f->file, "r");
    if (!src) {
        puts("Source unavailable in current directory");
        return;
    }
    int c = 0;
    for (long n = 1; c != EOF && n <= f->line + 2L; n++) {
        c = getc(src);
        if (c == EOF) break;
        int display = n >= f->line - 2;
        if (display) printf("%s %ld ", n == f->line ? "->" : "  ", n);
        while (c != EOF && c != '\n') {
            if (display) putchar(c);
            c = getc(src);
        }
        if (display) putchar('\n');
    }
    fclose(src);
}

/* Use our own cursor so that stopping inside a strtok loop is harmless. */
static int read_command(char *line, char **words) {
    printf("(srvrdbg) ");
    fflush(stdout);
    int used = 0, c;
    while ((c = getchar()) != EOF && c != '\n' && c != '\r') {
        if (used == COMMAND) continue;
        if (c == '\b' || c == 127) {
            if (used) used--;
        } else line[used++] = c;
    }
    if (used == COMMAND) {
        puts("Command too long");
        return 0;
    }
    if (c == EOF && !used) return -1;
    line[used] = '\0';
    int count = 0;
    char *p = line;
    while (*p) {
        if (*p == ' ' || *p == '\t') { p++; continue; }
        if (count == 6) { puts("Too many arguments"); return 0; }
        words[count++] = p;
        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) *p++ = 0;
    }
    return count;
}

static void interact(const struct frame *f, struct locals vars) {
    location(f);
    for (;;) {
        char line[COMMAND], *words[6];
        int count = read_command(line, words);
        if (count < 0) { detached = 1; return; }
        if (!count) continue;
        const char *cmd = words[0];
        if (count >= 2 && (!strcmp(cmd, "break") || !strcmp(cmd, "b"))) {
            add_break(f, words, count);
        } else if (count == 2 && !strcmp(cmd, "delete")) {
            int n = number(words[1]);
            if (!strcmp(words[1], "all")) memset(breaks, 0, sizeof(breaks));
            else if (n && n <= MAX_BREAKS && *breaks[n-1].name) breaks[n-1].name[0] = 0;
            else puts("No such breakpoint");
        } else if (count == 2 && (!strcmp(cmd, "print") || !strcmp(cmd, "p"))) {
            show(lookup(vars, words[1]));
        } else if (count != 1) {
            puts("Invalid command or arguments. Try help.");
        } else if (!strcmp(cmd, "help") || !strcmp(cmd, "h")) {
            puts("break FUNCTION|FILE:LINE|LINE [if NAME == INTEGER]\n"
                 "breaks  delete NUMBER|all  list  bt  locals  print NAME\n"
                 "continue  step  next  finish  detach  quit");
        } else if (!strcmp(cmd, "breaks")) {
            for (int i = 0; i < MAX_BREAKS; i++)
                if (*breaks[i].name) describe(i);
        } else if (!strcmp(cmd, "list") || !strcmp(cmd, "l")) {
            list_source(f);
        } else if (!strcmp(cmd, "bt")) {
            for (int i = depth; i; i--) {
                printf("#%d ", depth - i);
                location(&stack[i-1]);
            }
        } else if (!strcmp(cmd, "locals")) {
            for (unsigned i = 0; i < vars.count; i++) show(&vars.values[i]);
        } else if (!strcmp(cmd, "step") || !strcmp(cmd, "s")) {
            stop_depth = MAX_FRAMES;
            return;
        } else if (!strcmp(cmd, "next") || !strcmp(cmd, "n")) {
            stop_depth = depth;
            return;
        } else if (!strcmp(cmd, "finish")) {
            stop_depth = depth - 1;
            return;
        } else if (!strcmp(cmd, "continue") || !strcmp(cmd, "c")) {
            stop_depth = 0;
            return;
        } else if (!strcmp(cmd, "detach")) {
            detached = 1;
            return;
        } else if (!strcmp(cmd, "quit") || !strcmp(cmd, "q")) {
            exit(EXIT_FAILURE);
        } else puts("Unknown command. Try help.");
    }
}

static void disable(void) {
    detached = 1;
    puts("srvrdbg detached: unbalanced instrumentation or stack limit");
}

void srvrdbg_visit(const char *file, int line, const char *function,
                   int enter, const struct srvrdbg_value *values, unsigned count) {
    if (detached) return;
    int saved = errno;
    if (enter && depth == MAX_FRAMES) disable();
    else if (!enter && (!depth || strcmp(function, stack[depth-1].function))) disable();
    else {
        if (enter) depth++;
        struct frame *f = &stack[depth-1];
        f->file = file;
        f->line = line;
        f->function = function;
        struct locals vars = { values, count };
        int stop = depth <= stop_depth;
        for (int i = 0; i < MAX_BREAKS; i++) {
            if (!matches(&breaks[i], f, enter, vars)) continue;
            printf("Hit breakpoint %d\n", i + 1);
            stop = 1;
            break;
        }
        if (stop) interact(f, vars);
    }
    errno = saved;
}

void srvrdbg_leave(const char *function) {
    if (detached) return;
    if (depth && !strcmp(function, stack[depth-1].function)) {
        depth--;
    } else {
        int saved = errno;
        disable();
        errno = saved;
    }
}
