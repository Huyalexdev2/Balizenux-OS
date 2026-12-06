#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "cc.h"

#define MAX_MACROS 512

struct macro {
    char *name;
    char *body;
    char *params[16];
    int nparams;
    int func_like;
};

static struct macro macros[MAX_MACROS];
static int nmacros = 0;

void pp_add_define(const char *name, const char *val) {
    for (int i = 0; i < nmacros; i++) {
        if (strcmp(macros[i].name, name) == 0) {
            free(macros[i].body);
            macros[i].body = strdup(val ? val : "");
            macros[i].func_like = 0;
            return;
        }
    }
    if (nmacros < MAX_MACROS) {
        macros[nmacros].name = strdup(name);
        macros[nmacros].body = strdup(val ? val : "");
        macros[nmacros].func_like = 0;
        macros[nmacros].nparams = 0;
        nmacros++;
    }
}

static void pp_undef(const char *name) {
    for (int i = 0; i < nmacros; i++) {
        if (strcmp(macros[i].name, name) == 0) {
            free(macros[i].name);
            free(macros[i].body);
            for (int j = 0; j < macros[i].nparams; j++) free(macros[i].params[j]);
            for (int j = i; j < nmacros - 1; j++) macros[j] = macros[j + 1];
            nmacros--;
            return;
        }
    }
}

static struct macro *pp_find(const char *name) {
    for (int i = 0; i < nmacros; i++) {
        if (strcmp(macros[i].name, name) == 0) return &macros[i];
    }
    return NULL;
}

static char *read_text_file(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 0) { fclose(fp); return NULL; }
    char *buf = (char *)malloc((size_t)sz + 2);
    if (!buf) { fclose(fp); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    buf[n] = '\n';
    buf[n + 1] = '\0';
    fclose(fp);
    return buf;
}

static char *strip_comments(const char *src) {
    size_t len = strlen(src);
    char *out = (char *)malloc(len + 2);
    size_t j = 0;
    int in_str = 0, in_chr = 0;
    for (size_t i = 0; i < len; i++) {
        if (!in_chr && src[i] == '"' && (i == 0 || src[i - 1] != '\\')) in_str = !in_str;
        else if (!in_str && src[i] == '\'' && (i == 0 || src[i - 1] != '\\')) in_chr = !in_chr;
        if (!in_str && !in_chr && src[i] == '/' && src[i + 1] == '/') {
            while (i < len && src[i] != '\n') i++;
            if (i < len) out[j++] = '\n';
            continue;
        }
        if (!in_str && !in_chr && src[i] == '/' && src[i + 1] == '*') {
            i += 2;
            while (i + 1 < len && !(src[i] == '*' && src[i + 1] == '/')) {
                if (src[i] == '\n') out[j++] = '\n';
                i++;
            }
            i++;
            out[j++] = ' ';
            continue;
        }
        out[j++] = src[i];
    }
    out[j] = '\0';
    return out;
}

static char *expand_macros_line(const char *line, int depth);

static long eval_pp_expr(const char *s, const char **endp);

static long eval_pp_primary(const char *s, const char **endp) {
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '(') {
        long v = eval_pp_expr(s + 1, &s);
        while (*s == ' ' || *s == '\t') s++;
        if (*s == ')') s++;
        *endp = s;
        return v;
    }
    if (*s == '!') {
        long v = eval_pp_primary(s + 1, &s);
        *endp = s;
        return !v;
    }
    if (strncmp(s, "defined", 7) == 0 && !isalnum((unsigned char)s[7]) && s[7] != '_') {
        s += 7;
        while (*s == ' ' || *s == '\t') s++;
        int parens = 0;
        if (*s == '(') { parens = 1; s++; }
        while (*s == ' ' || *s == '\t') s++;
        char id[128];
        size_t k = 0;
        while ((isalnum((unsigned char)*s) || *s == '_') && k < 127) id[k++] = *s++;
        id[k] = '\0';
        if (parens) {
            while (*s == ' ' || *s == '\t') s++;
            if (*s == ')') s++;
        }
        *endp = s;
        return pp_find(id) != NULL ? 1 : 0;
    }
    if (isdigit((unsigned char)*s) || *s == '-') {
        char *ep = NULL;
        long v = strtol(s, &ep, 0);
        *endp = ep;
        return v;
    }
    if (isalpha((unsigned char)*s) || *s == '_') {
        char id[128];
        size_t k = 0;
        while ((isalnum((unsigned char)*s) || *s == '_') && k < 127) id[k++] = *s++;
        id[k] = '\0';
        *endp = s;
        struct macro *m = pp_find(id);
        if (m && m->body[0]) return strtol(m->body, NULL, 0);
        return 0;
    }
    *endp = s;
    return 0;
}

static long eval_pp_cmp(const char *s, const char **endp) {
    long lhs = eval_pp_primary(s, &s);
    for (;;) {
        while (*s == ' ' || *s == '\t') s++;
        if (strncmp(s, "==", 2) == 0) { lhs = (lhs == eval_pp_primary(s + 2, &s)); }
        else if (strncmp(s, "!=", 2) == 0) { lhs = (lhs != eval_pp_primary(s + 2, &s)); }
        else if (strncmp(s, "<=", 2) == 0) { lhs = (lhs <= eval_pp_primary(s + 2, &s)); }
        else if (strncmp(s, ">=", 2) == 0) { lhs = (lhs >= eval_pp_primary(s + 2, &s)); }
        else if (*s == '<') { lhs = (lhs < eval_pp_primary(s + 1, &s)); }
        else if (*s == '>') { lhs = (lhs > eval_pp_primary(s + 1, &s)); }
        else break;
    }
    *endp = s;
    return lhs;
}

static long eval_pp_and(const char *s, const char **endp) {
    long lhs = eval_pp_cmp(s, &s);
    for (;;) {
        while (*s == ' ' || *s == '\t') s++;
        if (strncmp(s, "&&", 2) == 0) {
            long rhs = eval_pp_cmp(s + 2, &s);
            lhs = (lhs && rhs);
        } else break;
    }
    *endp = s;
    return lhs;
}

static long eval_pp_expr(const char *s, const char **endp) {
    long lhs = eval_pp_and(s, &s);
    for (;;) {
        while (*s == ' ' || *s == '\t') s++;
        if (strncmp(s, "||", 2) == 0) {
            long rhs = eval_pp_and(s + 2, &s);
            lhs = (lhs || rhs);
        } else break;
    }
    *endp = s;
    return lhs;
}

static char *expand_macros_line(const char *line, int depth) {
    if (depth > 16) return strdup(line);
    size_t cap = strlen(line) * 2 + 64;
    size_t len = 0;
    char *out = (char *)malloc(cap);
    int in_str = 0, in_chr = 0;
    for (size_t i = 0; line[i]; ) {
        if (!in_chr && line[i] == '"' && (i == 0 || line[i - 1] != '\\')) {
            in_str = !in_str;
            if (len + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
            out[len++] = line[i++];
            continue;
        }
        if (!in_str && line[i] == '\'' && (i == 0 || line[i - 1] != '\\')) {
            in_chr = !in_chr;
            if (len + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
            out[len++] = line[i++];
            continue;
        }
        if (!in_str && !in_chr && (isalpha((unsigned char)line[i]) || line[i] == '_')) {
            char id[128];
            size_t k = 0;
            size_t start = i;
            while ((isalnum((unsigned char)line[i]) || line[i] == '_') && k < 127) {
                id[k++] = line[i++];
            }
            id[k] = '\0';
            struct macro *m = pp_find(id);
            if (m && !m->func_like) {
                char *exp = expand_macros_line(m->body, depth + 1);
                size_t el = strlen(exp);
                while (len + el + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
                memcpy(out + len, exp, el);
                len += el;
                free(exp);
                continue;
            }
            if (m && m->func_like) {
                size_t j = i;
                while (line[j] == ' ' || line[j] == '\t') j++;
                if (line[j] == '(') {
                    j++;
                    char *args[16];
                    int nargs = 0;
                    int pdepth = 1;
                    size_t astart = j;
                    while (line[j] && pdepth > 0) {
                        if (line[j] == '(') pdepth++;
                        else if (line[j] == ')') pdepth--;
                        else if (line[j] == ',' && pdepth == 1 && nargs < 15) {
                            args[nargs++] = strndup(line + astart, j - astart);
                            astart = j + 1;
                        }
                        if (pdepth > 0) j++;
                    }
                    if (j > astart || nargs > 0) {
                        args[nargs++] = strndup(line + astart, j - astart);
                    }
                    if (line[j] == ')') j++;
                    i = j;

                    char sub[2048];
                    size_t sl = 0;
                    const char *b = m->body;
                    for (size_t bi = 0; b[bi] && sl + 16 < sizeof(sub); ) {
                        if (isalpha((unsigned char)b[bi]) || b[bi] == '_') {
                            char pid[128];
                            size_t pk = 0;
                            while ((isalnum((unsigned char)b[bi]) || b[bi] == '_') && pk < 127) pid[pk++] = b[bi++];
                            pid[pk] = '\0';
                            int matched = -1;
                            for (int pi = 0; pi < m->nparams && pi < nargs; pi++) {
                                if (strcmp(m->params[pi], pid) == 0) { matched = pi; break; }
                            }
                            if (matched >= 0) {
                                size_t al = strlen(args[matched]);
                                if (sl + al < sizeof(sub)) { memcpy(sub + sl, args[matched], al); sl += al; }
                            } else {
                                if (sl + pk < sizeof(sub)) { memcpy(sub + sl, pid, pk); sl += pk; }
                            }
                        } else {
                            sub[sl++] = b[bi++];
                        }
                    }
                    sub[sl] = '\0';
                    for (int ai = 0; ai < nargs; ai++) free(args[ai]);
                    char *exp = expand_macros_line(sub, depth + 1);
                    size_t el = strlen(exp);
                    while (len + el + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
                    memcpy(out + len, exp, el);
                    len += el;
                    free(exp);
                    continue;
                }
            }
            size_t rawl = i - start;
            while (len + rawl + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
            memcpy(out + len, line + start, rawl);
            len += rawl;
            continue;
        }
        if (len + 2 >= cap) { cap *= 2; out = (char *)realloc(out, cap); }
        out[len++] = line[i++];
    }
    out[len] = '\0';
    return out;
}

static void pp_append(char **out, size_t *len, size_t *cap, const char *s) {
    size_t sl = strlen(s);
    if (*len + sl + 2 >= *cap) {
        *cap = (*cap ? *cap * 2 : 8192) + sl + 64;
        *out = (char *)realloc(*out, *cap);
    }
    memcpy(*out + *len, s, sl);
    *len += sl;
    (*out)[*len] = '\0';
}

static char *find_include_path(const char *cur_file, const char *inc, int angled, struct pp_state *pp) {
    char cand[512];
    if (!angled && cur_file) {
        const char *sl = strrchr(cur_file, '/');
        if (sl) {
            size_t dl = (size_t)(sl - cur_file);
            if (dl + 1 + strlen(inc) + 1 < sizeof(cand)) {
                memcpy(cand, cur_file, dl);
                cand[dl] = '/';
                strcpy(cand + dl + 1, inc);
                FILE *f = fopen(cand, "r");
                if (f) { fclose(f); return strdup(cand); }
            }
        }
    }
    for (int i = 0; i < pp->n_inc; i++) {
        snprintf(cand, sizeof(cand), "%s/%s", pp->inc_dirs[i], inc);
        FILE *f = fopen(cand, "r");
        if (f) { fclose(f); return strdup(cand); }
    }
    return NULL;
}

static int pp_process_text(const char *cur_file, const char *text, struct pp_state *pp,
                           char **out, size_t *len, size_t *cap, int depth) {
    if (depth > 24) return 1;
    char *clean = strip_comments(text);
    int cond_stack[64];
    int cond_taken[64];
    int ctop = 0;

    char *p = clean;
    while (*p) {
        char *eol = strchr(p, '\n');
        size_t llen = eol ? (size_t)(eol - p) : strlen(p);
        char *line = strndup(p, llen);
        p = eol ? eol + 1 : p + llen;

        while (strlen(line) > 0 && line[strlen(line) - 1] == '\\' && *p) {
            line[strlen(line) - 1] = '\0';
            char *eol2 = strchr(p, '\n');
            size_t l2 = eol2 ? (size_t)(eol2 - p) : strlen(p);
            char *next = (char *)malloc(strlen(line) + l2 + 2);
            strcpy(next, line);
            strncat(next, p, l2);
            free(line);
            line = next;
            p = eol2 ? eol2 + 1 : p + l2;
        }

        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        int active = 1;
        for (int i = 0; i < ctop; i++) {
            if (!cond_stack[i]) { active = 0; break; }
        }

        if (*s == '#') {
            s++;
            while (*s == ' ' || *s == '\t') s++;
            char dir[32];
            size_t dk = 0;
            while ((isalpha((unsigned char)*s) || *s == '_') && dk < 31) dir[dk++] = *s++;
            dir[dk] = '\0';
            while (*s == ' ' || *s == '\t') s++;

            if (strcmp(dir, "ifdef") == 0 || strcmp(dir, "ifndef") == 0) {
                char id[128];
                size_t ik = 0;
                while ((isalnum((unsigned char)*s) || *s == '_') && ik < 127) id[ik++] = *s++;
                id[ik] = '\0';
                int is_def = pp_find(id) != NULL;
                int cond = (strcmp(dir, "ifdef") == 0) ? is_def : !is_def;
                if (ctop < 64) {
                    cond_stack[ctop] = active && cond;
                    cond_taken[ctop] = cond;
                    ctop++;
                }
            } else if (strcmp(dir, "if") == 0) {
                const char *ep = NULL;
                int cond = eval_pp_expr(s, &ep) != 0;
                if (ctop < 64) {
                    cond_stack[ctop] = active && cond;
                    cond_taken[ctop] = cond;
                    ctop++;
                }
            } else if (strcmp(dir, "elif") == 0) {
                if (ctop > 0) {
                    int parent_act = 1;
                    for (int i = 0; i < ctop - 1; i++) if (!cond_stack[i]) parent_act = 0;
                    if (!cond_taken[ctop - 1]) {
                        const char *ep = NULL;
                        int cond = eval_pp_expr(s, &ep) != 0;
                        cond_stack[ctop - 1] = parent_act && cond;
                        if (cond) cond_taken[ctop - 1] = 1;
                    } else {
                        cond_stack[ctop - 1] = 0;
                    }
                }
            } else if (strcmp(dir, "else") == 0) {
                if (ctop > 0) {
                    int parent_act = 1;
                    for (int i = 0; i < ctop - 1; i++) if (!cond_stack[i]) parent_act = 0;
                    cond_stack[ctop - 1] = parent_act && !cond_taken[ctop - 1];
                    cond_taken[ctop - 1] = 1;
                }
            } else if (strcmp(dir, "endif") == 0) {
                if (ctop > 0) ctop--;
            } else if (active) {
                if (strcmp(dir, "define") == 0) {
                    char id[128];
                    size_t ik = 0;
                    while ((isalnum((unsigned char)*s) || *s == '_') && ik < 127) id[ik++] = *s++;
                    id[ik] = '\0';
                    if (*s == '(') {
                        s++;
                        char *params[16];
                        int np = 0;
                        while (*s && *s != ')' && np < 16) {
                            while (*s == ' ' || *s == '\t' || *s == ',') s++;
                            if (*s == ')') break;
                            char pid[64];
                            size_t pk = 0;
                            while ((isalnum((unsigned char)*s) || *s == '_') && pk < 63) pid[pk++] = *s++;
                            pid[pk] = '\0';
                            if (pk > 0) params[np++] = strdup(pid);
                        }
                        if (*s == ')') s++;
                        while (*s == ' ' || *s == '\t') s++;
                        pp_undef(id);
                        if (nmacros < MAX_MACROS) {
                            macros[nmacros].name = strdup(id);
                            macros[nmacros].body = strdup(s);
                            macros[nmacros].func_like = 1;
                            macros[nmacros].nparams = np;
                            for (int pi = 0; pi < np; pi++) macros[nmacros].params[pi] = params[pi];
                            nmacros++;
                        }
                    } else {
                        while (*s == ' ' || *s == '\t') s++;
                        pp_add_define(id, s);
                    }
                } else if (strcmp(dir, "undef") == 0) {
                    char id[128];
                    size_t ik = 0;
                    while ((isalnum((unsigned char)*s) || *s == '_') && ik < 127) id[ik++] = *s++;
                    id[ik] = '\0';
                    pp_undef(id);
                } else if (strcmp(dir, "include") == 0) {
                    int angled = (*s == '<');
                    char endc = angled ? '>' : '"';
                    if (*s == '<' || *s == '"') {
                        s++;
                        char inc[256];
                        size_t ik = 0;
                        while (*s && *s != endc && ik < 255) inc[ik++] = *s++;
                        inc[ik] = '\0';
                        char *ipath = find_include_path(cur_file, inc, angled, pp);
                        if (ipath) {
                            char *itxt = read_text_file(ipath);
                            if (itxt) {
                                pp_process_text(ipath, itxt, pp, out, len, cap, depth + 1);
                                free(itxt);
                            }
                            free(ipath);
                        } else {
                            fprintf(stderr, "cc: header not found: %s\n", inc);
                        }
                    }
                }
            }
            pp_append(out, len, cap, "\n");
            free(line);
            continue;
        }

        if (active) {
            char *exp = expand_macros_line(line, 0);
            pp_append(out, len, cap, exp);
            pp_append(out, len, cap, "\n");
            free(exp);
        } else {
            pp_append(out, len, cap, "\n");
        }
        free(line);
    }

    free(clean);
    return 0;
}

char *pp_preprocess_file(const char *path, struct pp_state *pp) {
    pp_add_define("__x86_64__", "1");
    pp_add_define("__balizenux__", "1");
    if (pp->cxx_mode) pp_add_define("__cplusplus", "201402L");

    char *raw = read_text_file(path);
    if (!raw) return NULL;
    char *out = NULL;
    size_t len = 0, cap = 0;
    pp_process_text(path, raw, pp, &out, &len, &cap, 0);
    free(raw);
    return out;
}

static enum tok_kind lookup_kw(const char *s) {
    if (strcmp(s, "void") == 0) return TK_KW_VOID;
    if (strcmp(s, "char") == 0) return TK_KW_CHAR;
    if (strcmp(s, "short") == 0) return TK_KW_SHORT;
    if (strcmp(s, "int") == 0) return TK_KW_INT;
    if (strcmp(s, "long") == 0) return TK_KW_LONG;
    if (strcmp(s, "unsigned") == 0) return TK_KW_UNSIGNED;
    if (strcmp(s, "signed") == 0) return TK_KW_SIGNED;
    if (strcmp(s, "bool") == 0 || strcmp(s, "_Bool") == 0) return TK_KW_BOOL;
    if (strcmp(s, "struct") == 0) return TK_KW_STRUCT;
    if (strcmp(s, "class") == 0) return TK_KW_CLASS;
    if (strcmp(s, "union") == 0) return TK_KW_UNION;
    if (strcmp(s, "enum") == 0) return TK_KW_ENUM;
    if (strcmp(s, "typedef") == 0) return TK_KW_TYPEDEF;
    if (strcmp(s, "extern") == 0) return TK_KW_EXTERN;
    if (strcmp(s, "static") == 0) return TK_KW_STATIC;
    if (strcmp(s, "const") == 0) return TK_KW_CONST;
    if (strcmp(s, "inline") == 0) return TK_KW_INLINE;
    if (strcmp(s, "if") == 0) return TK_KW_IF;
    if (strcmp(s, "else") == 0) return TK_KW_ELSE;
    if (strcmp(s, "while") == 0) return TK_KW_WHILE;
    if (strcmp(s, "do") == 0) return TK_KW_DO;
    if (strcmp(s, "for") == 0) return TK_KW_FOR;
    if (strcmp(s, "switch") == 0) return TK_KW_SWITCH;
    if (strcmp(s, "case") == 0) return TK_KW_CASE;
    if (strcmp(s, "default") == 0) return TK_KW_DEFAULT;
    if (strcmp(s, "break") == 0) return TK_KW_BREAK;
    if (strcmp(s, "continue") == 0) return TK_KW_CONTINUE;
    if (strcmp(s, "return") == 0) return TK_KW_RETURN;
    if (strcmp(s, "sizeof") == 0) return TK_KW_SIZEOF;
    if (strcmp(s, "namespace") == 0) return TK_KW_NAMESPACE;
    if (strcmp(s, "using") == 0) return TK_KW_USING;
    if (strcmp(s, "public") == 0) return TK_KW_PUBLIC;
    if (strcmp(s, "private") == 0) return TK_KW_PRIVATE;
    if (strcmp(s, "protected") == 0) return TK_KW_PROTECTED;
    if (strcmp(s, "new") == 0) return TK_KW_NEW;
    if (strcmp(s, "delete") == 0) return TK_KW_DELETE;
    if (strcmp(s, "true") == 0) return TK_KW_TRUE;
    if (strcmp(s, "false") == 0) return TK_KW_FALSE;
    if (strcmp(s, "nullptr") == 0) return TK_KW_NULLPTR;
    if (strcmp(s, "this") == 0) return TK_KW_THIS;
    if (strcmp(s, "operator") == 0) return TK_KW_OPERATOR;
    if (strcmp(s, "goto") == 0) return TK_KW_GOTO;
    return TK_IDENT;
}

int tokenize(const char *src, struct token **out_toks, int *out_cnt) {
    int cap = 1024;
    int cnt = 0;
    struct token *toks = (struct token *)malloc((size_t)cap * sizeof(struct token));
    int line = 1;

    for (size_t i = 0; src[i]; ) {
        if (src[i] == '\n') { line++; i++; continue; }
        if (isspace((unsigned char)src[i])) { i++; continue; }

        if (cnt + 2 >= cap) {
            cap *= 2;
            toks = (struct token *)realloc(toks, (size_t)cap * sizeof(struct token));
        }
        struct token *t = &toks[cnt];
        memset(t, 0, sizeof(*t));
        t->line = line;

        if (src[i] == '"') {
            i++;
            size_t k = 0;
            while (src[i] && src[i] != '"' && k < 254) {
                if (src[i] == '\\' && src[i + 1]) {
                    t->text[k++] = src[i++];
                    t->text[k++] = src[i++];
                } else {
                    t->text[k++] = src[i++];
                }
            }
            if (src[i] == '"') i++;
            t->text[k] = '\0';
            t->kind = TK_STR;
            cnt++;
            continue;
        }
        if (src[i] == '\'') {
            i++;
            int64_t val = 0;
            if (src[i] == '\\' && src[i + 1]) {
                i++;
                if (src[i] == 'n') val = '\n';
                else if (src[i] == 't') val = '\t';
                else if (src[i] == 'r') val = '\r';
                else if (src[i] == '0') val = '\0';
                else if (src[i] == '\\') val = '\\';
                else if (src[i] == '\'') val = '\'';
                else val = (unsigned char)src[i];
                i++;
            } else if (src[i]) {
                val = (unsigned char)src[i++];
            }
            if (src[i] == '\'') i++;
            t->kind = TK_CHAR;
            t->ival = val;
            cnt++;
            continue;
        }
        if (isdigit((unsigned char)src[i])) {
            char *ep = NULL;
            t->ival = (int64_t)strtoull(src + i, &ep, 0);
            i = (size_t)(ep - src);
            while (src[i] == 'u' || src[i] == 'U' || src[i] == 'l' || src[i] == 'L') i++;
            t->kind = TK_NUM;
            cnt++;
            continue;
        }
        if (isalpha((unsigned char)src[i]) || src[i] == '_') {
            size_t k = 0;
            while ((isalnum((unsigned char)src[i]) || src[i] == '_') && k < 254) {
                t->text[k++] = src[i++];
            }
            t->text[k] = '\0';
            t->kind = lookup_kw(t->text);
            cnt++;
            continue;
        }

        const char *m3[] = { "<<=", ">>=", "...", NULL };
        const char *m2[] = { "::", "->", "<<", ">>", "<=", ">=", "==", "!=", "&&", "||", "++", "--", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", NULL };
        int matched = 0;
        for (int m = 0; m3[m]; m++) {
            if (strncmp(src + i, m3[m], 3) == 0) {
                strcpy(t->text, m3[m]);
                t->kind = TK_PUNCT;
                i += 3;
                cnt++;
                matched = 1;
                break;
            }
        }
        if (matched) continue;
        for (int m = 0; m2[m]; m++) {
            if (strncmp(src + i, m2[m], 2) == 0) {
                strcpy(t->text, m2[m]);
                t->kind = TK_PUNCT;
                i += 2;
                cnt++;
                matched = 1;
                break;
            }
        }
        if (matched) continue;

        t->text[0] = src[i++];
        t->text[1] = '\0';
        t->kind = TK_PUNCT;
        cnt++;
    }

    toks[cnt].kind = TK_EOF;
    toks[cnt].line = line;
    cnt++;
    *out_toks = toks;
    *out_cnt = cnt;
    return 0;
}
