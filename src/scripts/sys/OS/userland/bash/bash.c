#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>
#include <sys/wait.h>
#include "bash.h"

int g_last_status = 0;
int g_should_exit = 0;
int g_exit_code = 0;
int g_return_flag = 0;
int g_return_code = 0;
char *g_pos_args[64];
int g_pos_argc = 0;
char g_argv0[128] = "/bin/bash";

static char *run_cmd_subst(const char *cmd) {
    int pfd[2];
    if (pipe(pfd) != 0) return strdup("");
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1);
        close(pfd[1]);
        int rc = sh_exec_line(cmd);
        _exit(rc);
    }
    close(pfd[1]);
    size_t cap = 1024;
    size_t len = 0;
    char *out = (char *)malloc(cap);
    if (!out) {
        close(pfd[0]);
        waitpid(pid, NULL, 0);
        return strdup("");
    }
    ssize_t n;
    char buf[256];
    while ((n = read(pfd[0], buf, sizeof(buf))) > 0) {
        if (len + (size_t)n + 1 >= cap) {
            cap *= 2;
            char *nb = (char *)realloc(out, cap);
            if (!nb) break;
            out = nb;
        }
        memcpy(out + len, buf, (size_t)n);
        len += (size_t)n;
    }
    close(pfd[0]);
    waitpid(pid, NULL, 0);
    while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r')) {
        len--;
    }
    out[len] = '\0';
    return out;
}

static char *expand_word(const char *raw, int *had_quotes) {
    size_t cap = 512;
    size_t len = 0;
    char *out = (char *)malloc(cap);
    if (!out) return strdup("");
    int in_sq = 0;
    int in_dq = 0;
    if (had_quotes) *had_quotes = 0;

    for (size_t i = 0; raw[i]; i++) {
        char c = raw[i];
        if (!in_dq && c == '\'') {
            in_sq = !in_sq;
            if (had_quotes) *had_quotes = 1;
            continue;
        }
        if (!in_sq && c == '"') {
            in_dq = !in_dq;
            if (had_quotes) *had_quotes = 1;
            continue;
        }
        if (!in_sq && c == '\\' && raw[i + 1]) {
            i++;
            if (len + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
            out[len++] = raw[i];
            continue;
        }
        if (!in_sq && c == '$' && raw[i + 1] == '(') {
            i += 2;
            int depth = 1;
            size_t start = i;
            while (raw[i] && depth > 0) {
                if (raw[i] == '(') depth++;
                else if (raw[i] == ')') depth--;
                if (depth > 0) i++;
            }
            char *subcmd = strndup(raw + start, i - start);
            char *res = run_cmd_subst(subcmd);
            free(subcmd);
            size_t rlen = strlen(res);
            while (len + rlen + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
            memcpy(out + len, res, rlen);
            len += rlen;
            free(res);
            continue;
        }
        if (!in_sq && c == '`') {
            i++;
            size_t start = i;
            while (raw[i] && raw[i] != '`') i++;
            char *subcmd = strndup(raw + start, i - start);
            char *res = run_cmd_subst(subcmd);
            free(subcmd);
            size_t rlen = strlen(res);
            while (len + rlen + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
            memcpy(out + len, res, rlen);
            len += rlen;
            free(res);
            continue;
        }
        if (!in_sq && c == '$' && raw[i + 1]) {
            char vbuf[64];
            const char *val = NULL;
            if (raw[i + 1] == '?') {
                snprintf(vbuf, sizeof(vbuf), "%d", g_last_status);
                val = vbuf;
                i++;
            } else if (raw[i + 1] == '$') {
                snprintf(vbuf, sizeof(vbuf), "%d", getpid());
                val = vbuf;
                i++;
            } else if (raw[i + 1] == '#') {
                snprintf(vbuf, sizeof(vbuf), "%d", g_pos_argc);
                val = vbuf;
                i++;
            } else if (raw[i + 1] == '0') {
                val = g_argv0;
                i++;
            } else if (isdigit((unsigned char)raw[i + 1])) {
                int idx = raw[i + 1] - '1';
                val = (idx >= 0 && idx < g_pos_argc) ? g_pos_args[idx] : "";
                i++;
            } else if (raw[i + 1] == '@' || raw[i + 1] == '*') {
                char joined[1024] = "";
                for (int k = 0; k < g_pos_argc; k++) {
                    if (k > 0) strcat(joined, " ");
                    strcat(joined, g_pos_args[k]);
                }
                size_t rlen = strlen(joined);
                while (len + rlen + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
                memcpy(out + len, joined, rlen);
                len += rlen;
                i++;
                continue;
            } else if (raw[i + 1] == '{') {
                i += 2;
                size_t start = i;
                while (raw[i] && raw[i] != '}') i++;
                char *vname = strndup(raw + start, i - start);
                if (strcmp(vname, "user") == 0) val = sh_get_var("USER");
                else if (strcmp(vname, "hostname") == 0) val = sh_get_var("HOSTNAME");
                else if (strcmp(vname, "folder") == 0) val = sh_get_var("PWD");
                else val = sh_get_var(vname);
                free(vname);
            } else if (isalpha((unsigned char)raw[i + 1]) || raw[i + 1] == '_') {
                size_t start = ++i;
                while (isalnum((unsigned char)raw[i]) || raw[i] == '_') i++;
                char *vname = strndup(raw + start, i - start);
                val = sh_get_var(vname);
                free(vname);
                i--;
            } else {
                if (len + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
                out[len++] = '$';
                continue;
            }
            if (val) {
                size_t vlen = strlen(val);
                while (len + vlen + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
                memcpy(out + len, val, vlen);
                len += vlen;
            }
            continue;
        }
        if (len + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
        out[len++] = c;
    }
    out[len] = '\0';
    return out;
}

static int split_tokens(const char *line, char **tokens, int max_tok) {
    int count = 0;
    size_t i = 0;
    while (line[i] && count < max_tok) {
        while (line[i] == ' ' || line[i] == '\t' || line[i] == '\r' || line[i] == '\n') i++;
        if (!line[i]) break;
        if (line[i] == '#') break;

        if (line[i] == '|' || line[i] == '&' || line[i] == ';' || line[i] == '<' || line[i] == '>') {
            if ((line[i] == '|' && line[i + 1] == '|') ||
                (line[i] == '&' && line[i + 1] == '&') ||
                (line[i] == '>' && line[i + 1] == '>')) {
                tokens[count++] = strndup(line + i, 2);
                i += 2;
            } else {
                tokens[count++] = strndup(line + i, 1);
                i += 1;
            }
            continue;
        }
        if ((line[i] == '2' || line[i] == '1') && line[i + 1] == '>') {
            if (line[i + 2] == '&' && (line[i + 3] == '1' || line[i + 3] == '2')) {
                tokens[count++] = strndup(line + i, 4);
                i += 4;
                continue;
            }
            if (line[i + 2] == '>') {
                tokens[count++] = strndup(line + i, 3);
                i += 3;
                continue;
            }
            tokens[count++] = strndup(line + i, 2);
            i += 2;
            continue;
        }

        size_t start = i;
        int in_sq = 0, in_dq = 0, parens = 0;
        while (line[i]) {
            char c = line[i];
            if (!in_dq && c == '\'') in_sq = !in_sq;
            else if (!in_sq && c == '"') in_dq = !in_dq;
            else if (!in_sq && c == '\\' && line[i + 1]) { i += 2; continue; }
            else if (!in_sq && c == '$' && line[i + 1] == '(') { parens++; i += 2; continue; }
            else if (parens > 0 && c == ')') parens--;
            else if (!in_sq && !in_dq && parens == 0) {
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
                    c == '|' || c == '&' || c == ';' || c == '<' || c == '>') {
                    break;
                }
            }
            i++;
        }
        tokens[count++] = strndup(line + start, i - start);
    }
    return count;
}

struct simple_cmd {
    char *argv[BASH_MAX_ARGS];
    int argc;
    char *redir_in;
    char *redir_out;
    int redir_out_append;
    char *redir_err;
    int redir_err_append;
    int err_to_out;
    int out_to_err;
};

static int apply_redirs(struct simple_cmd *c) {
    if (c->redir_in) {
        int fd = open(c->redir_in, O_RDONLY);
        if (fd < 0) { perror(c->redir_in); return -1; }
        dup2(fd, 0);
        if (fd > 2) close(fd);
    }
    if (c->redir_out) {
        int fl = O_WRONLY | O_CREAT | (c->redir_out_append ? O_APPEND : O_TRUNC);
        int fd = open(c->redir_out, fl, 0644);
        if (fd < 0) { perror(c->redir_out); return -1; }
        dup2(fd, 1);
        if (fd > 2) close(fd);
    }
    if (c->redir_err) {
        int fl = O_WRONLY | O_CREAT | (c->redir_err_append ? O_APPEND : O_TRUNC);
        int fd = open(c->redir_err, fl, 0644);
        if (fd < 0) { perror(c->redir_err); return -1; }
        dup2(fd, 2);
        if (fd > 2) close(fd);
    }
    if (c->err_to_out) dup2(1, 2);
    if (c->out_to_err) dup2(2, 1);
    return 0;
}

static int run_pipeline(char **toks, int ntok, int background, const char *raw_line) {
    struct simple_cmd cmds[16];
    memset(cmds, 0, sizeof(cmds));
    int ncmds = 1;

    for (int i = 0; i < ntok; i++) {
        if (strcmp(toks[i], "|") == 0) {
            if (ncmds < 16) ncmds++;
            continue;
        }
        struct simple_cmd *sc = &cmds[ncmds - 1];
        if (strcmp(toks[i], "<") == 0 && i + 1 < ntok) {
            sc->redir_in = expand_word(toks[++i], NULL);
        } else if ((strcmp(toks[i], ">") == 0 || strcmp(toks[i], "1>") == 0) && i + 1 < ntok) {
            sc->redir_out = expand_word(toks[++i], NULL);
            sc->redir_out_append = 0;
        } else if ((strcmp(toks[i], ">>") == 0 || strcmp(toks[i], "1>>") == 0) && i + 1 < ntok) {
            sc->redir_out = expand_word(toks[++i], NULL);
            sc->redir_out_append = 1;
        } else if (strcmp(toks[i], "2>") == 0 && i + 1 < ntok) {
            sc->redir_err = expand_word(toks[++i], NULL);
            sc->redir_err_append = 0;
        } else if (strcmp(toks[i], "2>>") == 0 && i + 1 < ntok) {
            sc->redir_err = expand_word(toks[++i], NULL);
            sc->redir_err_append = 1;
        } else if (strcmp(toks[i], "2>&1") == 0) {
            sc->err_to_out = 1;
        } else if (strcmp(toks[i], "1>&2") == 0) {
            sc->out_to_err = 1;
        } else if (sc->argc + 1 < BASH_MAX_ARGS) {
            int quoted = 0;
            char *exp = expand_word(toks[i], &quoted);
            if (sc->argc == 0 && !quoted) {
                const char *al = sh_get_alias(exp);
                if (al) {
                    char *atoks[64];
                    int ac = split_tokens(al, atoks, 64);
                    for (int k = 0; k < ac && sc->argc + 1 < BASH_MAX_ARGS; k++) {
                        sc->argv[sc->argc++] = expand_word(atoks[k], NULL);
                        free(atoks[k]);
                    }
                    free(exp);
                    continue;
                }
            }
            sc->argv[sc->argc++] = exp;
        }
    }

    int ret = 0;
    if (ncmds == 1 && !background) {
        struct simple_cmd *sc = &cmds[0];
        if (sc->argc == 0) goto cleanup;

        int all_assigns = 1;
        for (int i = 0; i < sc->argc; i++) {
            char *eq = strchr(sc->argv[i], '=');
            if (!eq || eq == sc->argv[i]) { all_assigns = 0; break; }
            for (const char *p = sc->argv[i]; p < eq; p++) {
                if (!isalnum((unsigned char)*p) && *p != '_') { all_assigns = 0; break; }
            }
        }
        if (all_assigns) {
            for (int i = 0; i < sc->argc; i++) {
                char *eq = strchr(sc->argv[i], '=');
                *eq = '\0';
                sh_set_var(sc->argv[i], eq + 1, 0, 0, 0);
                *eq = '=';
            }
            ret = 0;
            goto cleanup;
        }

        if (sh_is_builtin(sc->argv[0])) {
            int s0 = dup(0), s1 = dup(1), s2 = dup(2);
            if (apply_redirs(sc) == 0) {
                ret = sh_run_builtin(sc->argc, sc->argv);
            } else {
                ret = 1;
            }
            dup2(s0, 0); dup2(s1, 1); dup2(s2, 2);
            close(s0); close(s1); close(s2);
            goto cleanup;
        }
    }

    int prev_read = -1;
    pid_t pids[16];
    for (int i = 0; i < ncmds; i++) {
        int pfd[2] = { -1, -1 };
        if (i + 1 < ncmds) {
            if (pipe(pfd) != 0) { perror("pipe"); break; }
        }
        pid_t pid = fork();
        if (pid == 0) {
            if (prev_read >= 0) { dup2(prev_read, 0); close(prev_read); }
            if (pfd[1] >= 0) { dup2(pfd[1], 1); close(pfd[0]); close(pfd[1]); }
            if (apply_redirs(&cmds[i]) != 0) _exit(1);
            if (cmds[i].argc == 0) _exit(0);
            if (sh_is_builtin(cmds[i].argv[0])) {
                _exit(sh_run_builtin(cmds[i].argc, cmds[i].argv));
            }
            execvp(cmds[i].argv[0], cmds[i].argv);
            fprintf(stderr, "bash: %s: command not found\n", cmds[i].argv[0]);
            _exit(127);
        }
        pids[i] = pid;
        if (prev_read >= 0) close(prev_read);
        if (pfd[1] >= 0) close(pfd[1]);
        prev_read = pfd[0];
    }
    if (prev_read >= 0) close(prev_read);

    if (background) {
        sh_add_job(pids[ncmds - 1], raw_line);
        ret = 0;
    } else {
        for (int i = 0; i < ncmds; i++) {
            int st = 0;
            if (pids[i] > 0) {
                waitpid(pids[i], &st, 0);
                if (i == ncmds - 1) {
                    ret = WIFEXITED(st) ? WEXITSTATUS(st) : 1;
                }
            }
        }
    }

cleanup:
    for (int i = 0; i < ncmds; i++) {
        for (int j = 0; j < cmds[i].argc; j++) free(cmds[i].argv[j]);
        if (cmds[i].redir_in) free(cmds[i].redir_in);
        if (cmds[i].redir_out) free(cmds[i].redir_out);
        if (cmds[i].redir_err) free(cmds[i].redir_err);
    }
    return ret;
}

int sh_exec_line(const char *line) {
    char *toks[256];
    int ntok = split_tokens(line, toks, 256);
    if (ntok == 0) return g_last_status;

    int start = 0;
    int skip_next = 0;
    for (int i = 0; i <= ntok; i++) {
        int is_end = (i == ntok);
        int is_semi = (!is_end && strcmp(toks[i], ";") == 0);
        int is_and = (!is_end && strcmp(toks[i], "&&") == 0);
        int is_or = (!is_end && strcmp(toks[i], "||") == 0);
        int is_bg = (!is_end && strcmp(toks[i], "&") == 0);

        if (is_end || is_semi || is_and || is_or || is_bg) {
            if (!skip_next && i > start) {
                g_last_status = run_pipeline(toks + start, i - start, is_bg, line);
            }
            skip_next = 0;
            if (is_and && g_last_status != 0) skip_next = 1;
            if (is_or && g_last_status == 0) skip_next = 1;
            start = i + 1;
            if (g_should_exit || g_return_flag) break;
        }
    }

    for (int i = 0; i < ntok; i++) free(toks[i]);
    return g_last_status;
}

static int is_keyword(const char *line, const char *kw) {
    while (*line == ' ' || *line == '\t') line++;
    size_t kl = strlen(kw);
    return strncmp(line, kw, kl) == 0 &&
           (line[kl] == '\0' || line[kl] == ' ' || line[kl] == '\t' || line[kl] == ';');
}

static int run_script_lines(char **lines, int nlines) {
    int i = 0;
    while (i < nlines && !g_should_exit && !g_return_flag) {
        const char *l = lines[i];
        while (*l == ' ' || *l == '\t') l++;
        if (*l == '\0' || *l == '#') { i++; continue; }

        if (is_keyword(l, "if")) {
            char cond_cmd[512] = "";
            const char *cstart = l + 2;
            const char *semi = strstr(cstart, "; then");
            if (semi) {
                size_t cl = (size_t)(semi - cstart);
                if (cl >= sizeof(cond_cmd)) cl = sizeof(cond_cmd) - 1;
                memcpy(cond_cmd, cstart, cl);
                cond_cmd[cl] = '\0';
            } else {
                strncpy(cond_cmd, cstart, sizeof(cond_cmd) - 1);
            }
            int depth = 1;
            int then_idx = -1, else_idx = -1, fi_idx = -1;
            if (semi) then_idx = i;
            for (int j = i + 1; j < nlines; j++) {
                if (is_keyword(lines[j], "if")) depth++;
                else if (is_keyword(lines[j], "fi")) {
                    depth--;
                    if (depth == 0) { fi_idx = j; break; }
                } else if (depth == 1) {
                    if (then_idx < 0 && is_keyword(lines[j], "then")) then_idx = j;
                    else if (else_idx < 0 && is_keyword(lines[j], "else")) else_idx = j;
                }
            }
            if (fi_idx < 0) fi_idx = nlines - 1;
            int cond_ok = (sh_exec_line(cond_cmd) == 0);
            int bstart = (then_idx >= 0 ? then_idx + 1 : i + 1);
            int bend = (else_idx >= 0 ? else_idx : fi_idx);
            if (cond_ok) {
                if (bend > bstart) run_script_lines(lines + bstart, bend - bstart);
            } else if (else_idx >= 0 && fi_idx > else_idx + 1) {
                run_script_lines(lines + else_idx + 1, fi_idx - (else_idx + 1));
            }
            i = fi_idx + 1;
            continue;
        }

        if (is_keyword(l, "while")) {
            char cond_cmd[512] = "";
            const char *cstart = l + 5;
            const char *semi = strstr(cstart, "; do");
            if (semi) {
                size_t cl = (size_t)(semi - cstart);
                if (cl >= sizeof(cond_cmd)) cl = sizeof(cond_cmd) - 1;
                memcpy(cond_cmd, cstart, cl);
                cond_cmd[cl] = '\0';
            } else {
                strncpy(cond_cmd, cstart, sizeof(cond_cmd) - 1);
            }
            int depth = 1, do_idx = (semi ? i : -1), done_idx = -1;
            for (int j = i + 1; j < nlines; j++) {
                if (is_keyword(lines[j], "while") || is_keyword(lines[j], "for")) depth++;
                else if (is_keyword(lines[j], "done")) {
                    depth--;
                    if (depth == 0) { done_idx = j; break; }
                } else if (depth == 1 && do_idx < 0 && is_keyword(lines[j], "do")) {
                    do_idx = j;
                }
            }
            if (done_idx < 0) done_idx = nlines - 1;
            int bstart = (do_idx >= 0 ? do_idx + 1 : i + 1);
            while (!g_should_exit && !g_return_flag && sh_exec_line(cond_cmd) == 0) {
                if (done_idx > bstart) run_script_lines(lines + bstart, done_idx - bstart);
            }
            i = done_idx + 1;
            continue;
        }

        if (is_keyword(l, "for")) {
            char copy[512];
            strncpy(copy, l + 3, sizeof(copy) - 1);
            copy[sizeof(copy) - 1] = '\0';
            char *do_pos = strstr(copy, "; do");
            if (do_pos) *do_pos = '\0';
            char *ftoks[64];
            int nft = split_tokens(copy, ftoks, 64);
            int depth = 1, do_idx = (do_pos ? i : -1), done_idx = -1;
            for (int j = i + 1; j < nlines; j++) {
                if (is_keyword(lines[j], "while") || is_keyword(lines[j], "for")) depth++;
                else if (is_keyword(lines[j], "done")) {
                    depth--;
                    if (depth == 0) { done_idx = j; break; }
                } else if (depth == 1 && do_idx < 0 && is_keyword(lines[j], "do")) {
                    do_idx = j;
                }
            }
            if (done_idx < 0) done_idx = nlines - 1;
            int bstart = (do_idx >= 0 ? do_idx + 1 : i + 1);
            if (nft >= 3 && strcmp(ftoks[1], "in") == 0) {
                for (int k = 2; k < nft && !g_should_exit && !g_return_flag; k++) {
                    char *val = expand_word(ftoks[k], NULL);
                    sh_set_var(ftoks[0], val, 0, 0, 0);
                    free(val);
                    if (done_idx > bstart) run_script_lines(lines + bstart, done_idx - bstart);
                }
            }
            for (int k = 0; k < nft; k++) free(ftoks[k]);
            i = done_idx + 1;
            continue;
        }

        sh_exec_line(l);
        i++;
    }
    return g_last_status;
}

int sh_source_file(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return 1;
    char *lines[512];
    int n = 0;
    char buf[BASH_LINE_MAX];
    while (fgets(buf, sizeof(buf), fp) && n < 512) {
        size_t l = strlen(buf);
        while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = '\0';
        lines[n++] = strdup(buf);
    }
    fclose(fp);
    int prev_ret = g_return_flag;
    g_return_flag = 0;
    int rc = run_script_lines(lines, n);
    g_return_flag = prev_ret;
    for (int i = 0; i < n; i++) free(lines[i]);
    return rc;
}

static void print_prompt(void) {
    const char *ps1 = sh_get_var("PS1");
    if (!ps1) {
        ps1 = "\\e[1;32m\\u@\\h\\e[0m - \\e[1;34m\\w\\e[0m \\e[1;31m\\$\\e[0m ";
    }
    const char *user = sh_get_var("USER");
    if (!user) user = (getuid() == 0) ? "root" : "user";
    const char *host = sh_get_var("HOSTNAME");
    if (!host) host = "balizenux";
    char cwd[256];
    if (!getcwd(cwd, sizeof(cwd))) strcpy(cwd, "/");

    for (size_t i = 0; ps1[i]; i++) {
        if (ps1[i] == '\\' && ps1[i + 1]) {
            i++;
            if (ps1[i] == 'e') putchar('\033');
            else if (ps1[i] == '0' && ps1[i + 1] == '3' && ps1[i + 2] == '3') {
                putchar('\033');
                i += 2;
            } else if (ps1[i] == 'u') fputs(user, stdout);
            else if (ps1[i] == 'h') fputs(host, stdout);
            else if (ps1[i] == 'w') fputs(cwd, stdout);
            else if (ps1[i] == 'W') {
                const char *b = strrchr(cwd, '/');
                fputs((b && b[1]) ? b + 1 : cwd, stdout);
            } else if (ps1[i] == '$') putchar(getuid() == 0 ? '#' : '$');
            else if (ps1[i] == 'n') putchar('\n');
            else if (ps1[i] == '\\') putchar('\\');
            else if (ps1[i] == '[' || ps1[i] == ']') {}
            else putchar(ps1[i]);
        } else if (ps1[i] == '$' && ps1[i + 1] == '{') {
            i += 2;
            size_t st = i;
            while (ps1[i] && ps1[i] != '}') i++;
            char *vn = strndup(ps1 + st, i - st);
            if (strcmp(vn, "user") == 0) fputs(user, stdout);
            else if (strcmp(vn, "hostname") == 0) fputs(host, stdout);
            else if (strcmp(vn, "PWD") == 0 || strcmp(vn, "folder") == 0) fputs(cwd, stdout);
            else {
                const char *v = sh_get_var(vn);
                if (v) fputs(v, stdout);
            }
            free(vn);
        } else if (ps1[i] == '$' && ps1[i + 1] == '#') {
            putchar(getuid() == 0 ? '#' : '$');
            i++;
        } else {
            putchar(ps1[i]);
        }
    }
    fflush(stdout);
}

int main(int argc, char **argv) {
    if (argc > 0) strncpy(g_argv0, argv[0], sizeof(g_argv0) - 1);
    sh_init_vars();

    if (argc >= 3 && strcmp(argv[1], "-c") == 0) {
        for (int i = 3; i < argc && g_pos_argc < 64; i++) {
            g_pos_args[g_pos_argc++] = strdup(argv[i]);
        }
        return sh_exec_line(argv[2]);
    }
    if (argc >= 2 && strcmp(argv[1], "-i") != 0 && argv[1][0] != '-') {
        strncpy(g_argv0, argv[1], sizeof(g_argv0) - 1);
        for (int i = 2; i < argc && g_pos_argc < 64; i++) {
            g_pos_args[g_pos_argc++] = strdup(argv[i]);
        }
        return sh_source_file(argv[1]);
    }

    sh_source_file("/etc/profile");
    sh_source_file("/root/.bashrc");

    int interactive = isatty(0);
    if (interactive) {
        printf("\nBalizenux OS (Xmize Kernel x86_64) - /bin/bash\n");
    }

    char line[BASH_LINE_MAX];
    while (!g_should_exit) {
        sh_reap_jobs();
        if (interactive) {
            print_prompt();
        }
        if (!fgets(line, sizeof(line), stdin)) {
            if (interactive) putchar('\n');
            break;
        }
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
            line[--len] = '\0';
        }
        if (len == 0) continue;
        sh_add_history(line);
        sh_exec_line(line);
    }

    return g_should_exit ? g_exit_code : g_last_status;
}
