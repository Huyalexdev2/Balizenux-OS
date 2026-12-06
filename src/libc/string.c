#include "string.h"

size_t strlen(const char *s) {
    if (!s) {
        return 0;
    }
    size_t len = 0;
    while (s[len] != '\0') {
        len++;
    }
    return len;
}

int strcmp(const char *a, const char *b) {
    if (a == b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    size_t i = 0;
    while (a[i] != '\0' && a[i] == b[i]) {
        i++;
    }
    return (unsigned char)a[i] - (unsigned char)b[i];
}

int strncmp(const char *a, const char *b, size_t n) {
    if (n == 0 || a == b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    for (size_t i = 0; i < n; i++) {
        if (a[i] != b[i] || a[i] == '\0' || b[i] == '\0') {
            return (unsigned char)a[i] - (unsigned char)b[i];
        }
    }
    return 0;
}

char *strcpy(char *dst, const char *src) {
    if (!dst || !src) return dst;
    size_t i = 0;
    while (src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
    return dst;
}

char *strncpy(char *dst, const char *src, size_t n) {
    if (!dst || !src || n == 0) return dst;
    size_t i = 0;
    while (i < n && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    while (i < n) {
        dst[i++] = '\0';
    }
    return dst;
}

char *strcat(char *dst, const char *src) {
    if (!dst || !src) return dst;
    size_t dlen = strlen(dst);
    strcpy(dst + dlen, src);
    return dst;
}

char *strncat(char *dst, const char *src, size_t n) {
    if (!dst || !src) return dst;
    size_t dlen = strlen(dst);
    size_t i = 0;
    while (i < n && src[i] != '\0') {
        dst[dlen + i] = src[i];
        i++;
    }
    dst[dlen + i] = '\0';
    return dst;
}

char *strchr(const char *s, int c) {
    if (!s) return NULL;
    unsigned char target = (unsigned char)c;
    size_t i = 0;
    while (s[i] != '\0') {
        if ((unsigned char)s[i] == target) {
            return (char *)(s + i);
        }
        i++;
    }
    if (target == '\0') {
        return (char *)(s + i);
    }
    return NULL;
}

char *strrchr(const char *s, int c) {
    if (!s) return NULL;
    unsigned char target = (unsigned char)c;
    const char *last = NULL;
    size_t i = 0;
    while (s[i] != '\0') {
        if ((unsigned char)s[i] == target) {
            last = s + i;
        }
        i++;
    }
    if (target == '\0') {
        return (char *)(s + i);
    }
    return (char *)last;
}

char *strstr(const char *haystack, const char *needle) {
    if (!haystack || !needle) return NULL;
    if (needle[0] == '\0') return (char *)haystack;
    size_t nlen = strlen(needle);
    for (size_t i = 0; haystack[i] != '\0'; i++) {
        if (strncmp(haystack + i, needle, nlen) == 0) {
            return (char *)(haystack + i);
        }
    }
    return NULL;
}

char *strtok_r(char *str, const char *delim, char **saveptr) {
    char *s = str ? str : *saveptr;
    if (!s) return NULL;
    while (*s && strchr(delim, *s)) s++;
    if (*s == '\0') {
        *saveptr = NULL;
        return NULL;
    }
    char *start = s;
    while (*s && !strchr(delim, *s)) s++;
    if (*s) {
        *s = '\0';
        *saveptr = s + 1;
    } else {
        *saveptr = NULL;
    }
    return start;
}

char *strtok(char *str, const char *delim) {
    static char *saved = NULL;
    return strtok_r(str, delim, &saved);
}

void *memset(void *dst, int c, size_t n) {
    if (!dst) return NULL;
    unsigned char *p = (unsigned char *)dst;
    unsigned char v = (unsigned char)c;
    for (size_t i = 0; i < n; i++) {
        p[i] = v;
    }
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    if (!dst || !src) return dst;
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    for (size_t i = 0; i < n; i++) {
        d[i] = s[i];
    }
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    if (!dst || !src || n == 0 || dst == src) return dst;
    unsigned char *d = (unsigned char *)dst;
    const unsigned char *s = (const unsigned char *)src;
    if (d < s) {
        for (size_t i = 0; i < n; i++) {
            d[i] = s[i];
        }
    } else {
        for (size_t i = n; i > 0; i--) {
            d[i - 1] = s[i - 1];
        }
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    if (n == 0 || a == b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    const unsigned char *pa = (const unsigned char *)a;
    const unsigned char *pb = (const unsigned char *)b;
    for (size_t i = 0; i < n; i++) {
        if (pa[i] != pb[i]) {
            return (int)pa[i] - (int)pb[i];
        }
    }
    return 0;
}

void *memchr(const void *s, int c, size_t n) {
    if (!s) return NULL;
    const unsigned char *p = (const unsigned char *)s;
    unsigned char target = (unsigned char)c;
    for (size_t i = 0; i < n; i++) {
        if (p[i] == target) {
            return (void *)(p + i);
        }
    }
    return NULL;
}
