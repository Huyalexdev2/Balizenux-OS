#include "stdlib.h"
#include "string.h"
#include "unistd.h"
#include "ctype.h"
#include "sys/wait.h"

struct alloc_hdr {
    size_t size;
    int free;
    struct alloc_hdr *next;
};

static struct alloc_hdr *alloc_head = NULL;
static struct alloc_hdr *alloc_tail = NULL;

static size_t align16(size_t n) {
    return (n + 15U) & ~15U;
}

void *malloc(size_t size) {
    if (size == 0) {
        size = 1;
    }
    size_t req = align16(size);
    struct alloc_hdr *curr = alloc_head;
    while (curr) {
        if (curr->free && curr->size >= req) {
            if (curr->size >= req + sizeof(struct alloc_hdr) + 16U) {
                struct alloc_hdr *nxt = (struct alloc_hdr *)((uint8_t *)curr + sizeof(struct alloc_hdr) + req);
                nxt->size = curr->size - req - sizeof(struct alloc_hdr);
                nxt->free = 1;
                nxt->next = curr->next;
                curr->next = nxt;
                curr->size = req;
                if (alloc_tail == curr) {
                    alloc_tail = nxt;
                }
            }
            curr->free = 0;
            return (uint8_t *)curr + sizeof(struct alloc_hdr);
        }
        curr = curr->next;
    }

    size_t grow = sizeof(struct alloc_hdr) + req;
    void *mem = sbrk((intptr_t)grow);
    if (mem == (void *)-1) {
        return NULL;
    }
    struct alloc_hdr *blk = (struct alloc_hdr *)mem;
    blk->size = req;
    blk->free = 0;
    blk->next = NULL;
    if (!alloc_head) {
        alloc_head = blk;
    }
    if (alloc_tail) {
        alloc_tail->next = blk;
    }
    alloc_tail = blk;
    return (uint8_t *)blk + sizeof(struct alloc_hdr);
}

void *calloc(size_t nmemb, size_t size) {
    if (nmemb == 0 || size == 0) {
        return malloc(1);
    }
    if (nmemb > (size_t)-1 / size) {
        return NULL;
    }
    size_t total = nmemb * size;
    void *p = malloc(total);
    if (p) {
        memset(p, 0, total);
    }
    return p;
}

void free(void *ptr) {
    if (!ptr) {
        return;
    }
    struct alloc_hdr *blk = (struct alloc_hdr *)((uint8_t *)ptr - sizeof(struct alloc_hdr));
    blk->free = 1;
    struct alloc_hdr *curr = alloc_head;
    while (curr && curr->next) {
        if (curr->free && curr->next->free &&
            ((uint8_t *)curr + sizeof(struct alloc_hdr) + curr->size) == (uint8_t *)curr->next) {
            struct alloc_hdr *nxt = curr->next;
            curr->size += sizeof(struct alloc_hdr) + nxt->size;
            curr->next = nxt->next;
            if (alloc_tail == nxt) {
                alloc_tail = curr;
            }
            continue;
        }
        curr = curr->next;
    }
}

void *realloc(void *ptr, size_t size) {
    if (!ptr) {
        return malloc(size);
    }
    if (size == 0) {
        free(ptr);
        return NULL;
    }
    struct alloc_hdr *blk = (struct alloc_hdr *)((uint8_t *)ptr - sizeof(struct alloc_hdr));
    if (blk->size >= size) {
        return ptr;
    }
    void *newp = malloc(size);
    if (!newp) {
        return NULL;
    }
    memcpy(newp, ptr, blk->size < size ? blk->size : size);
    free(ptr);
    return newp;
}

char *strdup(const char *s) {
    if (!s) return NULL;
    size_t len = strlen(s) + 1;
    char *p = (char *)malloc(len);
    if (p) memcpy(p, s, len);
    return p;
}

char *strndup(const char *s, size_t n) {
    if (!s) return NULL;
    size_t len = strlen(s);
    if (len > n) len = n;
    char *p = (char *)malloc(len + 1);
    if (p) {
        memcpy(p, s, len);
        p[len] = '\0';
    }
    return p;
}

long strtol(const char *nptr, char **endptr, int base) {
    const char *s = nptr;
    while (isspace((unsigned char)*s)) s++;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') { s++; }

    if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
        base = 16;
    } else if (base == 0) {
        base = (*s == '0') ? 8 : 10;
    }

    long val = 0;
    const char *start = s;
    while (*s) {
        int d = -1;
        if (*s >= '0' && *s <= '9') d = *s - '0';
        else if (*s >= 'a' && *s <= 'z') d = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'Z') d = *s - 'A' + 10;
        if (d < 0 || d >= base) break;
        val = val * base + d;
        s++;
    }
    if (endptr) {
        *endptr = (char *)(s == start ? nptr : s);
    }
    return neg ? -val : val;
}

unsigned long strtoul(const char *nptr, char **endptr, int base) {
    return (unsigned long)strtol(nptr, endptr, base);
}

long long strtoll(const char *nptr, char **endptr, int base) {
    return (long long)strtol(nptr, endptr, base);
}

unsigned long long strtoull(const char *nptr, char **endptr, int base) {
    return (unsigned long long)strtoul(nptr, endptr, base);
}

int atoi(const char *s) {
    return (int)strtol(s, NULL, 10);
}

long atol(const char *s) {
    return strtol(s, NULL, 10);
}

int abs(int x) {
    return x < 0 ? -x : x;
}

long labs(long x) {
    return x < 0 ? -x : x;
}

void abort(void) {
    _exit(134);
}

void exit(int status) {
    _exit(status);
}

#define MAX_ENV 128
static char *env_storage[MAX_ENV + 1];
static int env_inited = 0;
char **environ = NULL;

void __libc_init_environ(char **envp) {
    if (env_inited) return;
    env_inited = 1;
    size_t i = 0;
    if (envp) {
        while (envp[i] && i < MAX_ENV) {
            env_storage[i] = envp[i];
            i++;
        }
    }
    env_storage[i] = NULL;
    environ = env_storage;
}

char *getenv(const char *name) {
    if (!name || !environ) return NULL;
    size_t nlen = strlen(name);
    for (size_t i = 0; environ[i]; i++) {
        if (strncmp(environ[i], name, nlen) == 0 && environ[i][nlen] == '=') {
            return environ[i] + nlen + 1;
        }
    }
    return NULL;
}

int setenv(const char *name, const char *value, int overwrite) {
    if (!name || !name[0] || strchr(name, '=') || !value) {
        return -1;
    }
    if (!environ) {
        __libc_init_environ(NULL);
    }
    size_t nlen = strlen(name);
    size_t vlen = strlen(value);
    for (size_t i = 0; environ[i]; i++) {
        if (strncmp(environ[i], name, nlen) == 0 && environ[i][nlen] == '=') {
            if (!overwrite) return 0;
            char *entry = (char *)malloc(nlen + 1 + vlen + 1);
            if (!entry) return -1;
            memcpy(entry, name, nlen);
            entry[nlen] = '=';
            memcpy(entry + nlen + 1, value, vlen + 1);
            environ[i] = entry;
            return 0;
        }
    }
    size_t count = 0;
    while (environ[count] && count < MAX_ENV) count++;
    if (count >= MAX_ENV) return -1;
    char *entry = (char *)malloc(nlen + 1 + vlen + 1);
    if (!entry) return -1;
    memcpy(entry, name, nlen);
    entry[nlen] = '=';
    memcpy(entry + nlen + 1, value, vlen + 1);
    environ[count] = entry;
    environ[count + 1] = NULL;
    return 0;
}

int unsetenv(const char *name) {
    if (!name || !environ) return -1;
    size_t nlen = strlen(name);
    for (size_t i = 0; environ[i]; i++) {
        if (strncmp(environ[i], name, nlen) == 0 && environ[i][nlen] == '=') {
            while (environ[i]) {
                environ[i] = environ[i + 1];
                i++;
            }
            return 0;
        }
    }
    return 0;
}

int system(const char *command) {
    if (!command) return 1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        char *argv[4];
        argv[0] = "/bin/bash";
        argv[1] = "-c";
        argv[2] = (char *)command;
        argv[3] = NULL;
        execve("/bin/bash", argv, environ);
        _exit(127);
    }
    int st = 0;
    if (waitpid(pid, &st, 0) < 0) return -1;
    return st;
}

void qsort(void *base, size_t nmemb, size_t size, int (*compar)(const void *, const void *)) {
    uint8_t *arr = (uint8_t *)base;
    if (!arr || nmemb < 2 || size == 0) return;
    uint8_t *tmp = (uint8_t *)malloc(size);
    if (!tmp) return;
    for (size_t i = 1; i < nmemb; i++) {
        memcpy(tmp, arr + i * size, size);
        size_t j = i;
        while (j > 0 && compar(arr + (j - 1) * size, tmp) > 0) {
            memcpy(arr + j * size, arr + (j - 1) * size, size);
            j--;
        }
        memcpy(arr + j * size, tmp, size);
    }
    free(tmp);
}
