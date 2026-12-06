#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include "bash.h"

// char **environ = NULL;

static struct shell_var vars[BASH_MAX_VARS];
static int var_count = 0;

static struct shell_alias aliases[BASH_MAX_ALIASES];
static int alias_count = 0;

static char *history[BASH_MAX_HISTORY];
static int hist_count = 0;

static struct shell_job jobs[BASH_MAX_JOBS];
static int next_job_id = 1;

static char *dir_stack[BASH_MAX_DIRSTACK];
static int dir_stack_top = 0;

static struct {
    const char *name;
    int enabled;
} shopt_flags[] = {
    { "expand_aliases", 1 },
    { "extglob", 0 },
    { "nullglob", 0 },
    { "dotglob", 0 },
    { NULL, 0 }
};

static char *disabled_builtins[32];
static int disabled_count = 0;

static const char *builtin_names[] = {
    "cd", "pwd", "pushd", "popd", "dirs",
    "export", "declare", "local", "readonly", "unset", "set", "shopt",
    "echo", "printf", "read", "mapfile", "readarray",
    "alias", "unalias", "source", ".", "eval", "exec", "exit", "return",
    "history", "jobs", "bg", "fg", "kill", "wait",
    "type", "help", "builtin", "command", "enable", "hash",
    "[", "test", "true", "false", ":",
    NULL
};

void sh_init_vars(void) {
    if (environ) {
        for (size_t i = 0; environ[i]; i++) {
            const char *eq = strchr(environ[i], '=');
            if (eq) {
                char *n = strndup(environ[i], (size_t)(eq - environ[i]));
                sh_set_var(n, eq + 1, 1, 0, 0);
                free(n);
            }
        }
    }
    if (!sh_get_var("PATH")) sh_set_var("PATH", "/bin:/usr/bin", 1, 0, 0);
    if (!sh_get_var("HOME")) sh_set_var("HOME", "/root", 1, 0, 0);
    if (!sh_get_var("USER")) sh_set_var("USER", getuid() == 0 ? "root" : "user", 1, 0, 0);
    if (!sh_get_var("HOSTNAME")) sh_set_var("HOSTNAME", "balizenux", 1, 0, 0);
    char cwd[256];
    if (getcwd(cwd, sizeof(cwd))) {
        sh_set_var("PWD", cwd, 1, 0, 0);
    }
}

const char *sh_get_var(const char *name) {
    if (!name) return NULL;
    for (int i = 0; i < var_count; i++) {
        if (strcmp(vars[i].name, name) == 0) {
            return vars[i].value;
        }
    }
    return getenv(name);
}

int sh_set_var(const char *name, const char *val, int exported, int readonly, int local) {
    if (!name || !name[0]) return 1;
    for (int i = 0; i < var_count; i++) {
        if (strcmp(vars[i].name, name) == 0) {
            if (vars[i].readonly) {
                fprintf(stderr, "bash: %s: readonly variable\n", name);
                return 1;
            }
            if (val) {
                free(vars[i].value);
                vars[i].value = strdup(val);
            }
            if (exported) vars[i].exported = 1;
            if (readonly) vars[i].readonly = 1;
            if (local) vars[i].local = 1;
            if (vars[i].exported && vars[i].value) {
                setenv(name, vars[i].value, 1);
            }
            return 0;
        }
    }
    if (var_count >= BASH_MAX_VARS) return 1;
    vars[var_count].name = strdup(name);
    vars[var_count].value = strdup(val ? val : "");
    vars[var_count].exported = exported;
    vars[var_count].readonly = readonly;
    vars[var_count].local = local;
    var_count++;
    if (exported) {
        setenv(name, val ? val : "", 1);
    }
    return 0;
}

int sh_unset_var(const char *name) {
    for (int i = 0; i < var_count; i++) {
        if (strcmp(vars[i].name, name) == 0) {
            if (vars[i].readonly) {
                fprintf(stderr, "bash: unset: %s: cannot unset: readonly variable\n", name);
                return 1;
            }
            free(vars[i].name);
            free(vars[i].value);
            for (int j = i; j < var_count - 1; j++) vars[j] = vars[j + 1];
            var_count--;
            break;
        }
    }
    unsetenv(name);
    return 0;
}

void sh_list_vars(int exported_only) {
    for (int i = 0; i < var_count; i++) {
        if (exported_only && !vars[i].exported) continue;
        printf("%s=%s\n", vars[i].name, vars[i].value);
    }
}

const char *sh_get_alias(const char *name) {
    for (int i = 0; i < alias_count; i++) {
        if (strcmp(aliases[i].name, name) == 0) return aliases[i].value;
    }
    return NULL;
}

void sh_set_alias(const char *name, const char *val) {
    for (int i = 0; i < alias_count; i++) {
        if (strcmp(aliases[i].name, name) == 0) {
            free(aliases[i].value);
            aliases[i].value = strdup(val);
            return;
        }
    }
    if (alias_count < BASH_MAX_ALIASES) {
        aliases[alias_count].name = strdup(name);
        aliases[alias_count].value = strdup(val);
        alias_count++;
    }
}

int sh_unset_alias(const char *name) {
    for (int i = 0; i < alias_count; i++) {
        if (strcmp(aliases[i].name, name) == 0) {
            free(aliases[i].name);
            free(aliases[i].value);
            for (int j = i; j < alias_count - 1; j++) aliases[j] = aliases[j + 1];
            alias_count--;
            return 0;
        }
    }
    return 1;
}

void sh_add_history(const char *line) {
    if (!line || !line[0]) return;
    if (hist_count >= BASH_MAX_HISTORY) {
        free(history[0]);
        for (int i = 0; i < hist_count - 1; i++) history[i] = history[i + 1];
        hist_count--;
    }
    history[hist_count++] = strdup(line);
}

void sh_add_job(pid_t pid, const char *cmd) {
    for (int i = 0; i < BASH_MAX_JOBS; i++) {
        if (!jobs[i].running) {
            jobs[i].id = next_job_id++;
            jobs[i].pid = pid;
            jobs[i].running = 1;
            strncpy(jobs[i].cmd, cmd ? cmd : "", sizeof(jobs[i].cmd) - 1);
            printf("[%d] %d\n", jobs[i].id, pid);
            return;
        }
    }
}

void sh_reap_jobs(void) {
    for (int i = 0; i < BASH_MAX_JOBS; i++) {
        if (jobs[i].running) {
            int st = 0;
            pid_t r = waitpid(jobs[i].pid, &st, WNOHANG);
            if (r > 0) {
                jobs[i].running = 0;
            }
        }
    }
}

static int is_disabled(const char *name) {
    for (int i = 0; i < disabled_count; i++) {
        if (strcmp(disabled_builtins[i], name) == 0) return 1;
    }
    return 0;
}

int sh_is_builtin(const char *cmd) {
    if (!cmd) return 0;
    for (int i = 0; builtin_names[i]; i++) {
        if (strcmp(builtin_names[i], cmd) == 0) {
            return !is_disabled(cmd);
        }
    }
    return 0;
}

static int bi_cd(int argc, char **argv) {
    const char *target = (argc > 1) ? argv[1] : sh_get_var("HOME");
    if (!target) target = "/";
    if (strcmp(target, "-") == 0) {
        target = sh_get_var("OLDPWD");
        if (!target) {
            fprintf(stderr, "bash: cd: OLDPWD not set\n");
            return 1;
        }
        puts(target);
    }
    char old[256];
    if (!getcwd(old, sizeof(old))) strcpy(old, "/");
    if (chdir(target) != 0) {
        perror("bash: cd");
        return 1;
    }
    sh_set_var("OLDPWD", old, 1, 0, 0);
    char cur[256];
    if (getcwd(cur, sizeof(cur))) {
        sh_set_var("PWD", cur, 1, 0, 0);
    }
    return 0;
}

static int bi_pwd(void) {
    char cur[256];
    if (!getcwd(cur, sizeof(cur))) {
        perror("pwd");
        return 1;
    }
    puts(cur);
    return 0;
}

static void print_dirstack(void) {
    char cur[256];
    if (!getcwd(cur, sizeof(cur))) strcpy(cur, "/");
    printf("%s", cur);
    for (int i = dir_stack_top - 1; i >= 0; i--) {
        printf(" %s", dir_stack[i]);
    }
    putchar('\n');
}

static int bi_pushd(int argc, char **argv) {
    if (argc < 2) {
        if (dir_stack_top == 0) {
            fprintf(stderr, "bash: pushd: no other directory\n");
            return 1;
        }
        char cur[256];
        getcwd(cur, sizeof(cur));
        char *top = dir_stack[dir_stack_top - 1];
        if (chdir(top) != 0) {
            perror("pushd");
            return 1;
        }
        dir_stack[dir_stack_top - 1] = strdup(cur);
        free(top);
        sh_set_var("PWD", dir_stack[dir_stack_top - 1], 1, 0, 0);
        print_dirstack();
        return 0;
    }
    char cur[256];
    if (!getcwd(cur, sizeof(cur))) strcpy(cur, "/");
    if (chdir(argv[1]) != 0) {
        perror("bash: pushd");
        return 1;
    }
    if (dir_stack_top < BASH_MAX_DIRSTACK) {
        dir_stack[dir_stack_top++] = strdup(cur);
    }
    getcwd(cur, sizeof(cur));
    sh_set_var("PWD", cur, 1, 0, 0);
    print_dirstack();
    return 0;
}

static int bi_popd(void) {
    if (dir_stack_top <= 0) {
        fprintf(stderr, "bash: popd: directory stack empty\n");
        return 1;
    }
    char *target = dir_stack[--dir_stack_top];
    int rc = chdir(target);
    if (rc != 0) perror("bash: popd");
    else {
        char cur[256];
        if (getcwd(cur, sizeof(cur))) sh_set_var("PWD", cur, 1, 0, 0);
        print_dirstack();
    }
    free(target);
    return rc != 0 ? 1 : 0;
}

static int bi_var_cmd(int argc, char **argv, int exported, int readonly, int local) {
    if (argc == 1) {
        sh_list_vars(exported && !readonly && !local);
        return 0;
    }
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-') continue;
        char *eq = strchr(argv[i], '=');
        if (eq) {
            *eq = '\0';
            rc |= sh_set_var(argv[i], eq + 1, exported, readonly, local);
            *eq = '=';
        } else {
            const char *cur = sh_get_var(argv[i]);
            rc |= sh_set_var(argv[i], cur ? cur : "", exported, readonly, local);
        }
    }
    return rc;
}

static int bi_echo(int argc, char **argv) {
    int nl = 1, esc = 0, i = 1;
    while (i < argc && argv[i][0] == '-' && argv[i][1] != '\0') {
        int valid = 1;
        for (size_t j = 1; argv[i][j]; j++) {
            if (argv[i][j] != 'n' && argv[i][j] != 'e' && argv[i][j] != 'E') valid = 0;
        }
        if (!valid) break;
        for (size_t j = 1; argv[i][j]; j++) {
            if (argv[i][j] == 'n') nl = 0;
            else if (argv[i][j] == 'e') esc = 1;
            else if (argv[i][j] == 'E') esc = 0;
        }
        i++;
    }
    for (int first = 1; i < argc; i++, first = 0) {
        if (!first) putchar(' ');
        if (!esc) {
            fputs(argv[i], stdout);
        } else {
            for (size_t k = 0; argv[i][k]; k++) {
                if (argv[i][k] == '\\' && argv[i][k + 1]) {
                    k++;
                    if (argv[i][k] == 'n') putchar('\n');
                    else if (argv[i][k] == 't') putchar('\t');
                    else if (argv[i][k] == 'e') putchar('\033');
                    else if (argv[i][k] == '\\') putchar('\\');
                    else { putchar('\\'); putchar(argv[i][k]); }
                } else {
                    putchar(argv[i][k]);
                }
            }
        }
    }
    if (nl) putchar('\n');
    return 0;
}

static int bi_printf(int argc, char **argv) {
    if (argc < 2) return 1;
    const char *fmt = argv[1];
    int argi = 2;
    for (size_t i = 0; fmt[i]; i++) {
        if (fmt[i] == '\\' && fmt[i + 1]) {
            i++;
            if (fmt[i] == 'n') putchar('\n');
            else if (fmt[i] == 't') putchar('\t');
            else if (fmt[i] == 'r') putchar('\r');
            else if (fmt[i] == 'e') putchar('\033');
            else if (fmt[i] == '\\') putchar('\\');
            else putchar(fmt[i]);
            continue;
        }
        if (fmt[i] != '%') {
            putchar(fmt[i]);
            continue;
        }
        i++;
        if (fmt[i] == '%') { putchar('%'); continue; }
        const char *a = argi < argc ? argv[argi++] : "";
        if (fmt[i] == 's') fputs(a, stdout);
        else if (fmt[i] == 'd' || fmt[i] == 'i') printf("%ld", strtol(a, NULL, 0));
        else if (fmt[i] == 'u') printf("%lu", strtoul(a, NULL, 0));
        else if (fmt[i] == 'x') printf("%lx", strtoul(a, NULL, 0));
        else if (fmt[i] == 'c') putchar(a[0]);
        else { putchar('%'); if (fmt[i]) putchar(fmt[i]); }
    }
    return 0;
}

static int bi_read(int argc, char **argv) {
    const char *prompt = NULL;
    int var_start = 1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            prompt = argv[++i];
            var_start = i + 1;
        } else if (strcmp(argv[i], "-r") == 0) {
            var_start = i + 1;
        } else {
            break;
        }
    }
    if (prompt) {
        fputs(prompt, stdout);
        fflush(stdout);
    }
    char line[1024];
    size_t pos = 0;
    while (pos + 1 < sizeof(line)) {
        char ch = 0;
        ssize_t n = read(0, &ch, 1);
        if (n <= 0) {
            if (pos == 0) return 1;
            break;
        }
        if (ch == '\n') break;
        line[pos++] = ch;
    }
    line[pos] = '\0';
    if (var_start >= argc) {
        sh_set_var("REPLY", line, 0, 0, 0);
        return 0;
    }
    char *p = line;
    for (int i = var_start; i < argc; i++) {
        while (*p == ' ' || *p == '\t') p++;
        if (i == argc - 1) {
            sh_set_var(argv[i], p, 0, 0, 0);
        } else {
            char *sp = p;
            while (*p && *p != ' ' && *p != '\t') p++;
            if (*p) *p++ = '\0';
            sh_set_var(argv[i], sp, 0, 0, 0);
        }
    }
    return 0;
}

static int bi_mapfile(int argc, char **argv) {
    const char *arr = "MAPFILE";
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-') {
            arr = argv[i];
            break;
        }
    }
    char line[1024];
    int idx = 0;
    while (fgets(line, sizeof(line), stdin)) {
        char k[140];
        snprintf(k, sizeof(k), "%s_%d", arr, idx++);
        size_t l = strlen(line);
        if (l > 0 && line[l - 1] == '\n') line[l - 1] = '\0';
        sh_set_var(k, line, 0, 0, 0);
    }
    char cnt[32];
    snprintf(cnt, sizeof(cnt), "%d", idx);
    char klen[140];
    snprintf(klen, sizeof(klen), "%s_COUNT", arr);
    sh_set_var(klen, cnt, 0, 0, 0);
    return 0;
}

static int bi_test(int argc, char **argv) {
    int end = argc;
    if (strcmp(argv[0], "[") == 0) {
        if (argc < 2 || strcmp(argv[argc - 1], "]") != 0) {
            fprintf(stderr, "bash: [: missing ]\n");
            return 2;
        }
        end--;
    }
    int n = end - 1;
    if (n <= 0) return 1;
    if (n == 1) return argv[1][0] != '\0' ? 0 : 1;
    if (n == 2) {
        if (strcmp(argv[1], "!") == 0) return argv[2][0] == '\0' ? 0 : 1;
        if (strcmp(argv[1], "-z") == 0) return argv[2][0] == '\0' ? 0 : 1;
        if (strcmp(argv[1], "-n") == 0) return argv[2][0] != '\0' ? 0 : 1;
        struct stat st;
        if (stat(argv[2], &st) != 0) return 1;
        if (strcmp(argv[1], "-e") == 0) return 0;
        if (strcmp(argv[1], "-f") == 0) return S_ISREG(st.st_mode) ? 0 : 1;
        if (strcmp(argv[1], "-d") == 0) return S_ISDIR(st.st_mode) ? 0 : 1;
        if (strcmp(argv[1], "-r") == 0 || strcmp(argv[1], "-w") == 0 || strcmp(argv[1], "-x") == 0) return 0;
        return 1;
    }
    if (n == 3) {
        const char *a = argv[1];
        const char *op = argv[2];
        const char *b = argv[3];
        if (strcmp(op, "=") == 0 || strcmp(op, "==") == 0) return strcmp(a, b) == 0 ? 0 : 1;
        if (strcmp(op, "!=") == 0) return strcmp(a, b) != 0 ? 0 : 1;
        long la = strtol(a, NULL, 10);
        long lb = strtol(b, NULL, 10);
        if (strcmp(op, "-eq") == 0) return la == lb ? 0 : 1;
        if (strcmp(op, "-ne") == 0) return la != lb ? 0 : 1;
        if (strcmp(op, "-lt") == 0) return la < lb ? 0 : 1;
        if (strcmp(op, "-le") == 0) return la <= lb ? 0 : 1;
        if (strcmp(op, "-gt") == 0) return la > lb ? 0 : 1;
        if (strcmp(op, "-ge") == 0) return la >= lb ? 0 : 1;
    }
    return 1;
}

static int find_in_path(const char *cmd, char *out, size_t max_len) {
    if (strchr(cmd, '/')) {
        struct stat st;
        if (stat(cmd, &st) == 0 && !S_ISDIR(st.st_mode)) {
            strncpy(out, cmd, max_len - 1);
            out[max_len - 1] = '\0';
            return 1;
        }
        return 0;
    }
    const char *path = sh_get_var("PATH");
    if (!path) path = "/bin:/usr/bin";
    const char *p = path;
    while (*p) {
        const char *c = strchr(p, ':');
        size_t dl = c ? (size_t)(c - p) : strlen(p);
        if (dl + 1 + strlen(cmd) + 1 < max_len) {
            memcpy(out, p, dl);
            out[dl] = '/';
            strcpy(out + dl + 1, cmd);
            struct stat st;
            if (stat(out, &st) == 0 && !S_ISDIR(st.st_mode)) {
                return 1;
            }
        }
        if (!c) break;
        p = c + 1;
    }
    return 0;
}

int sh_run_builtin(int argc, char **argv) {
    const char *cmd = argv[0];
    if (strcmp(cmd, "cd") == 0) return bi_cd(argc, argv);
    if (strcmp(cmd, "pwd") == 0) return bi_pwd();
    if (strcmp(cmd, "pushd") == 0) return bi_pushd(argc, argv);
    if (strcmp(cmd, "popd") == 0) return bi_popd();
    if (strcmp(cmd, "dirs") == 0) { print_dirstack(); return 0; }

    if (strcmp(cmd, "export") == 0) return bi_var_cmd(argc, argv, 1, 0, 0);
    if (strcmp(cmd, "declare") == 0) return bi_var_cmd(argc, argv, 0, 0, 0);
    if (strcmp(cmd, "local") == 0) return bi_var_cmd(argc, argv, 0, 0, 1);
    if (strcmp(cmd, "readonly") == 0) return bi_var_cmd(argc, argv, 0, 1, 0);
    if (strcmp(cmd, "unset") == 0) {
        int rc = 0;
        for (int i = 1; i < argc; i++) rc |= sh_unset_var(argv[i]);
        return rc;
    }
    if (strcmp(cmd, "set") == 0) {
        if (argc == 1) {
            sh_list_vars(0);
            return 0;
        }
        int start = 1;
        if (strcmp(argv[1], "--") == 0) start = 2;
        else if (argv[1][0] == '-' || argv[1][0] == '+') return 0;
        for (int i = 0; i < g_pos_argc; i++) free(g_pos_args[i]);
        g_pos_argc = 0;
        for (int i = start; i < argc && g_pos_argc < 64; i++) {
            g_pos_args[g_pos_argc++] = strdup(argv[i]);
        }
        return 0;
    }
    if (strcmp(cmd, "shopt") == 0) {
        if (argc == 1) {
            for (int i = 0; shopt_flags[i].name; i++) {
                printf("%-16s %s\n", shopt_flags[i].name, shopt_flags[i].enabled ? "on" : "off");
            }
            return 0;
        }
        int set_val = -1;
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "-s") == 0) set_val = 1;
            else if (strcmp(argv[i], "-u") == 0) set_val = 0;
            else {
                for (int j = 0; shopt_flags[j].name; j++) {
                    if (strcmp(shopt_flags[j].name, argv[i]) == 0) {
                        if (set_val >= 0) shopt_flags[j].enabled = set_val;
                        else printf("%-16s %s\n", shopt_flags[j].name, shopt_flags[j].enabled ? "on" : "off");
                    }
                }
            }
        }
        return 0;
    }

    if (strcmp(cmd, "echo") == 0) return bi_echo(argc, argv);
    if (strcmp(cmd, "printf") == 0) return bi_printf(argc, argv);
    if (strcmp(cmd, "read") == 0) return bi_read(argc, argv);
    if (strcmp(cmd, "mapfile") == 0 || strcmp(cmd, "readarray") == 0) return bi_mapfile(argc, argv);

    if (strcmp(cmd, "alias") == 0) {
        if (argc == 1) {
            for (int i = 0; i < alias_count; i++) {
                printf("alias %s='%s'\n", aliases[i].name, aliases[i].value);
            }
            return 0;
        }
        for (int i = 1; i < argc; i++) {
            char *eq = strchr(argv[i], '=');
            if (eq) {
                *eq = '\0';
                sh_set_alias(argv[i], eq + 1);
                *eq = '=';
            } else {
                const char *v = sh_get_alias(argv[i]);
                if (v) printf("alias %s='%s'\n", argv[i], v);
                else return 1;
            }
        }
        return 0;
    }
    if (strcmp(cmd, "unalias") == 0) {
        for (int i = 1; i < argc; i++) sh_unset_alias(argv[i]);
        return 0;
    }
    if (strcmp(cmd, "source") == 0 || strcmp(cmd, ".") == 0) {
        if (argc < 2) return 1;
        return sh_source_file(argv[1]);
    }
    if (strcmp(cmd, "eval") == 0) {
        char joined[BASH_LINE_MAX] = "";
        for (int i = 1; i < argc; i++) {
            if (i > 1) strcat(joined, " ");
            strcat(joined, argv[i]);
        }
        return sh_exec_line(joined);
    }
    if (strcmp(cmd, "exec") == 0) {
        if (argc < 2) return 0;
        execvp(argv[1], argv + 1);
        perror(argv[1]);
        return 127;
    }
    if (strcmp(cmd, "exit") == 0) {
        g_exit_code = argc > 1 ? atoi(argv[1]) : g_last_status;
        g_should_exit = 1;
        return g_exit_code;
    }
    if (strcmp(cmd, "return") == 0) {
        g_return_code = argc > 1 ? atoi(argv[1]) : g_last_status;
        g_return_flag = 1;
        return g_return_code;
    }
    if (strcmp(cmd, "history") == 0) {
        for (int i = 0; i < hist_count; i++) {
            printf("%5d  %s\n", i + 1, history[i]);
        }
        return 0;
    }
    if (strcmp(cmd, "jobs") == 0) {
        sh_reap_jobs();
        for (int i = 0; i < BASH_MAX_JOBS; i++) {
            if (jobs[i].running) {
                printf("[%d] Running  %d  %s\n", jobs[i].id, jobs[i].pid, jobs[i].cmd);
            }
        }
        return 0;
    }
    if (strcmp(cmd, "fg") == 0) {
        for (int i = BASH_MAX_JOBS - 1; i >= 0; i--) {
            if (jobs[i].running) {
                int st = 0;
                waitpid(jobs[i].pid, &st, 0);
                jobs[i].running = 0;
                return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
            }
        }
        fprintf(stderr, "bash: fg: current: no such job\n");
        return 1;
    }
    if (strcmp(cmd, "bg") == 0) {
        return 0;
    }
    if (strcmp(cmd, "kill") == 0) {
        int sig = SIGTERM;
        int i = 1;
        if (i < argc && argv[i][0] == '-') {
            sig = atoi(argv[i] + 1);
            if (sig == 0) sig = SIGKILL;
            i++;
        }
        int rc = 0;
        for (; i < argc; i++) {
            if (kill((pid_t)atoi(argv[i]), sig) != 0) {
                perror("bash: kill");
                rc = 1;
            }
        }
        return rc;
    }
    if (strcmp(cmd, "wait") == 0) {
        if (argc > 1) {
            int st = 0;
            waitpid((pid_t)atoi(argv[1]), &st, 0);
            return WIFEXITED(st) ? WEXITSTATUS(st) : 0;
        }
        for (int i = 0; i < BASH_MAX_JOBS; i++) {
            if (jobs[i].running) {
                int st = 0;
                waitpid(jobs[i].pid, &st, 0);
                jobs[i].running = 0;
            }
        }
        return 0;
    }

    if (strcmp(cmd, "type") == 0) {
        int rc = 0;
        for (int i = 1; i < argc; i++) {
            const char *al = sh_get_alias(argv[i]);
            char path[256];
            if (al) printf("%s is aliased to `%s'\n", argv[i], al);
            else if (sh_is_builtin(argv[i])) printf("%s is a shell builtin\n", argv[i]);
            else if (find_in_path(argv[i], path, sizeof(path))) printf("%s is %s\n", argv[i], path);
            else { printf("bash: type: %s: not found\n", argv[i]); rc = 1; }
        }
        return rc;
    }
    if (strcmp(cmd, "help") == 0) {
        printf("Balizenux bash built-ins:\n");
        for (int i = 0; builtin_names[i]; i++) {
            printf("  %-12s", builtin_names[i]);
            if ((i + 1) % 5 == 0) putchar('\n');
        }
        putchar('\n');
        return 0;
    }
    if (strcmp(cmd, "builtin") == 0) {
        if (argc < 2) return 0;
        if (!sh_is_builtin(argv[1])) {
            fprintf(stderr, "bash: builtin: %s: not a shell builtin\n", argv[1]);
            return 1;
        }
        return sh_run_builtin(argc - 1, argv + 1);
    }
    if (strcmp(cmd, "command") == 0) {
        int idx = 1;
        int vflag = 0;
        while (idx < argc && argv[idx][0] == '-') {
            if (strcmp(argv[idx], "-v") == 0) vflag = 1;
            idx++;
        }
        if (idx >= argc) return 0;
        if (vflag) {
            char path[256];
            if (sh_is_builtin(argv[idx])) { puts(argv[idx]); return 0; }
            if (find_in_path(argv[idx], path, sizeof(path))) { puts(path); return 0; }
            return 1;
        }
        if (sh_is_builtin(argv[idx])) return sh_run_builtin(argc - idx, argv + idx);
        pid_t pid = fork();
        if (pid == 0) {
            execvp(argv[idx], argv + idx);
            _exit(127);
        }
        int st = 0;
        waitpid(pid, &st, 0);
        return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
    }
    if (strcmp(cmd, "enable") == 0) {
        if (argc == 1) {
            for (int i = 0; builtin_names[i]; i++) {
                if (!is_disabled(builtin_names[i])) printf("enable %s\n", builtin_names[i]);
            }
            return 0;
        }
        int disable = 0;
        for (int i = 1; i < argc; i++) {
            if (strcmp(argv[i], "-n") == 0) disable = 1;
            else if (disable) {
                if (!is_disabled(argv[i]) && disabled_count < 32) {
                    disabled_builtins[disabled_count++] = strdup(argv[i]);
                }
            } else {
                for (int j = 0; j < disabled_count; j++) {
                    if (strcmp(disabled_builtins[j], argv[i]) == 0) {
                        free(disabled_builtins[j]);
                        for (int k = j; k < disabled_count - 1; k++) disabled_builtins[k] = disabled_builtins[k + 1];
                        disabled_count--;
                        break;
                    }
                }
            }
        }
        return 0;
    }
    if (strcmp(cmd, "hash") == 0) {
        return 0;
    }
    if (strcmp(cmd, "[") == 0 || strcmp(cmd, "test") == 0) return bi_test(argc, argv);
    if (strcmp(cmd, "true") == 0 || strcmp(cmd, ":") == 0) return 0;
    if (strcmp(cmd, "false") == 0) return 1;
    return 1;
}