#ifndef BALIZENUX_CC_H
#define BALIZENUX_CC_H

#include <stddef.h>
#include <stdint.h>

enum tok_kind {
    TK_EOF = 0,
    TK_IDENT,
    TK_NUM,
    TK_STR,
    TK_CHAR,
    TK_PUNCT,
    TK_KW_VOID, TK_KW_CHAR, TK_KW_SHORT, TK_KW_INT, TK_KW_LONG,
    TK_KW_UNSIGNED, TK_KW_SIGNED, TK_KW_BOOL,
    TK_KW_STRUCT, TK_KW_CLASS, TK_KW_UNION, TK_KW_ENUM,
    TK_KW_TYPEDEF, TK_KW_EXTERN, TK_KW_STATIC, TK_KW_CONST, TK_KW_INLINE,
    TK_KW_IF, TK_KW_ELSE, TK_KW_WHILE, TK_KW_DO, TK_KW_FOR,
    TK_KW_SWITCH, TK_KW_CASE, TK_KW_DEFAULT, TK_KW_BREAK, TK_KW_CONTINUE, TK_KW_RETURN,
    TK_KW_SIZEOF, TK_KW_NAMESPACE, TK_KW_USING, TK_KW_PUBLIC, TK_KW_PRIVATE, TK_KW_PROTECTED,
    TK_KW_NEW, TK_KW_DELETE, TK_KW_TRUE, TK_KW_FALSE, TK_KW_NULLPTR,
    TK_KW_THIS, TK_KW_OPERATOR, TK_KW_GOTO
};

struct token {
    enum tok_kind kind;
    char text[256];
    int64_t ival;
    int line;
};

struct pp_state {
    const char *inc_dirs[16];
    int n_inc;
    int cxx_mode;
};

char *pp_preprocess_file(const char *path, struct pp_state *pp);
void pp_add_define(const char *name, const char *val);
int tokenize(const char *src, struct token **out_toks, int *out_cnt);

#endif
