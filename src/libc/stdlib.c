#include "stdlib.h"
#include "string.h"
#include "unistd.h"
#include "heap.h"

void *malloc(size_t size) {
    return kmalloc(size);
}

void *calloc(size_t nmemb, size_t size) {
    if (nmemb == 0 || size == 0) {
        return NULL;
    }
    if (nmemb > (size_t)-1 / size) {
        return NULL;
    }
    size_t total = nmemb * size;
    void *p = kmalloc(total);
    if (p) {
        memset(p, 0, total);
    }
    return p;
}

void *realloc(void *ptr, size_t size) {
    if (!ptr) {
        return kmalloc(size);
    }
    if (size == 0) {
        kfree(ptr);
        return NULL;
    }
    void *new_ptr = kmalloc(size);
    if (!new_ptr) {
        return NULL;
    }
    memcpy(new_ptr, ptr, size);
    kfree(ptr);
    return new_ptr;
}

void free(void *ptr) {
    kfree(ptr);
}

int atoi(const char *s) {
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r') {
        i++;
    }
    int sign = 1;
    if (s[i] == '-') {
        sign = -1;
        i++;
    } else if (s[i] == '+') {
        i++;
    }
    int val = 0;
    while (s[i] >= '0' && s[i] <= '9') {
        val = val * 10 + (int)(s[i] - '0');
        i++;
    }
    return sign * val;
}

int abs(int x) {
    return x < 0 ? -x : x;
}

void abort(void) {
    _exit(134);
}

void exit(int status) {
    _exit(status);
}
