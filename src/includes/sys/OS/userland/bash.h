#ifndef BALIZENUX_BASH_H
#define BALIZENUX_BASH_H

#include <stddef.h>
#include <sys/types.h>

#define BASH_MAX_VARS     256
#define BASH_MAX_ALIASES  64
#define BASH_MAX_HISTORY  128
#define BASH_MAX_JOBS     32
#define BASH_MAX_DIRSTACK 32
#define BASH_MAX_ARGS     128
#define BASH_LINE_MAX     2048

struct shell_var {
    char *name;
    char *value;
    int exported;
    int readonly;
    int local;
};

struct shell_alias {
    char *name;
    char *value;
};

struct shell_job {
    int id;
    pid_t pid;
    int running;
    char cmd[128];
};

extern int g_last_status;
extern int g_should_exit;
extern int g_exit_code;
extern int g_return_flag;
extern int g_return_code;
extern char *g_pos_args[64];
extern int g_pos_argc;
extern char g_argv0[128];

const char *sh_get_var(const char *name);
int sh_set_var(const char *name, const char *val, int exported, int readonly, int local);
int sh_unset_var(const char *name);
void sh_list_vars(int exported_only);
const char *sh_get_alias(const char *name);
void sh_set_alias(const char *name, const char *val);
int sh_unset_alias(const char *name);
void sh_add_history(const char *line);
void sh_add_job(pid_t pid, const char *cmd);
void sh_reap_jobs(void);
void sh_init_vars(void);

int sh_is_builtin(const char *cmd);
int sh_run_builtin(int argc, char **argv);
int sh_exec_line(const char *line);
int sh_source_file(const char *path);

#endif
