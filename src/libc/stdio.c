#include <stdarg.h>
#include <stdint.h>
#include "stdio.h"
#include "stdlib.h"
#include "unistd.h"
#include "fcntl.h"
#include "string.h"
#include "errno.h"
#include "ctype.h"

extern int __sys_rename(const char *oldpath, const char *newpath);

static FILE std_files[3] = {
    { 0, O_RDONLY, 0, 0, -1 },
    { 1, O_WRONLY, 0, 0, -1 },
    { 2, O_WRONLY, 0, 0, -1 }
};

FILE *stdin  = &std_files[0];
FILE *stdout = &std_files[1];
FILE *stderr = &std_files[2];

static int parse_mode(const char *mode) {
    if (!mode) return -1;
    int flags = 0;
    if (mode[0] == 'r') {
        flags = (strchr(mode, '+') != NULL) ? O_RDWR : O_RDONLY;
    } else if (mode[0] == 'w') {
        flags = ((strchr(mode, '+') != NULL) ? O_RDWR : O_WRONLY) | O_CREAT | O_TRUNC;
    } else if (mode[0] == 'a') {
        flags = ((strchr(mode, '+') != NULL) ? O_RDWR : O_WRONLY) | O_CREAT | O_APPEND;
    } else {
        return -1;
    }
    return flags;
}

FILE *fopen(const char *pathname, const char *mode) {
    int flags = parse_mode(mode);
    if (flags < 0) {
        errno = EINVAL;
        return NULL;
    }
    int fd = open(pathname, flags, 0644);
    if (fd < 0) {
        return NULL;
    }
    FILE *f = (FILE *)malloc(sizeof(FILE));
    if (!f) {
        close(fd);
        return NULL;
    }
    f->fd = fd;
    f->flags = flags;
    f->eof = 0;
    f->err = 0;
    f->ungetc_buf = -1;
    return f;
}

FILE *fdopen(int fd, const char *mode) {
    int flags = parse_mode(mode);
    if (fd < 0 || flags < 0) {
        errno = EINVAL;
        return NULL;
    }
    FILE *f = (FILE *)malloc(sizeof(FILE));
    if (!f) return NULL;
    f->fd = fd;
    f->flags = flags;
    f->eof = 0;
    f->err = 0;
    f->ungetc_buf = -1;
    return f;
}

int fclose(FILE *stream) {
    if (!stream) return EOF;
    int rc = close(stream->fd);
    if (stream != stdin && stream != stdout && stream != stderr) {
        free(stream);
    }
    return rc == 0 ? 0 : EOF;
}

size_t fread(void *ptr, size_t size, size_t nmemb, FILE *stream) {
    if (!ptr || !stream || size == 0 || nmemb == 0) return 0;
    size_t total = size * nmemb;
    size_t got = 0;
    uint8_t *dst = (uint8_t *)ptr;
    if (stream->ungetc_buf >= 0 && total > 0) {
        dst[got++] = (uint8_t)stream->ungetc_buf;
        stream->ungetc_buf = -1;
    }
    while (got < total) {
        ssize_t n = read(stream->fd, dst + got, total - got);
        if (n < 0) {
            stream->err = 1;
            break;
        }
        if (n == 0) {
            stream->eof = 1;
            break;
        }
        got += (size_t)n;
    }
    return got / size;
}

size_t fwrite(const void *ptr, size_t size, size_t nmemb, FILE *stream) {
    if (!ptr || !stream || size == 0 || nmemb == 0) return 0;
    size_t total = size * nmemb;
    size_t sent = 0;
    const uint8_t *src = (const uint8_t *)ptr;
    while (sent < total) {
        ssize_t n = write(stream->fd, src + sent, total - sent);
        if (n <= 0) {
            stream->err = 1;
            break;
        }
        sent += (size_t)n;
    }
    return sent / size;
}

int fgetc(FILE *stream) {
    if (!stream) return EOF;
    if (stream->ungetc_buf >= 0) {
        int c = stream->ungetc_buf;
        stream->ungetc_buf = -1;
        return c;
    }
    unsigned char c = 0;
    ssize_t n = read(stream->fd, &c, 1);
    if (n <= 0) {
        if (n == 0) stream->eof = 1;
        else stream->err = 1;
        return EOF;
    }
    return (int)c;
}

int getc(FILE *stream) {
    return fgetc(stream);
}

int getchar(void) {
    return fgetc(stdin);
}

int ungetc(int c, FILE *stream) {
    if (!stream || c == EOF) return EOF;
    stream->ungetc_buf = (unsigned char)c;
    stream->eof = 0;
    return (unsigned char)c;
}

char *fgets(char *s, int size, FILE *stream) {
    if (!s || size <= 0 || !stream) return NULL;
    int i = 0;
    while (i + 1 < size) {
        int c = fgetc(stream);
        if (c == EOF) {
            if (i == 0) return NULL;
            break;
        }
        s[i++] = (char)c;
        if (c == '\n') break;
    }
    s[i] = '\0';
    return s;
}

int fputc(int c, FILE *stream) {
    if (!stream) return EOF;
    unsigned char ch = (unsigned char)c;
    if (write(stream->fd, &ch, 1) != 1) {
        stream->err = 1;
        return EOF;
    }
    return (int)ch;
}

int putc(int c, FILE *stream) {
    return fputc(c, stream);
}

int putchar(int c) {
    return fputc(c, stdout);
}

int fputs(const char *s, FILE *stream) {
    if (!s) s = "(null)";
    size_t len = strlen(s);
    if (len == 0) return 0;
    return fwrite(s, 1, len, stream) == len ? 0 : EOF;
}

int puts(const char *s) {
    if (fputs(s, stdout) == EOF) return EOF;
    return putchar('\n') == EOF ? EOF : 0;
}

struct fmt_out {
    char *dst;
    size_t cap;
    size_t pos;
    FILE *stream;
};

static void fout_ch(struct fmt_out *o, char c) {
    if (o->stream) {
        fputc((unsigned char)c, o->stream);
    } else if (o->dst && o->cap > 0 && o->pos + 1 < o->cap) {
        o->dst[o->pos] = c;
    }
    o->pos++;
}

static void fout_pad(struct fmt_out *o, char pad, int count) {
    for (int i = 0; i < count; i++) {
        fout_ch(o, pad);
    }
}

static void fout_str(struct fmt_out *o, const char *s, int width, int left_align, int has_prec, int prec) {
    if (!s) s = "(null)";
    int len = (int)strlen(s);
    if (has_prec && prec >= 0 && prec < len) {
        len = prec;
    }
    int pad = width > len ? width - len : 0;
    if (!left_align) fout_pad(o, ' ', pad);
    for (int i = 0; i < len; i++) {
        fout_ch(o, s[i]);
    }
    if (left_align) fout_pad(o, ' ', pad);
}

static void fout_num(struct fmt_out *o, uint64_t val, uint32_t base, int is_neg,
                     int upper, int prefix_hex, int width, int left_align, int zero_pad) {
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    char tmp[65];
    int len = 0;
    if (val == 0) {
        tmp[len++] = '0';
    } else {
        while (val > 0 && len < 64) {
            tmp[len++] = digits[val % base];
            val /= base;
        }
    }
    int pre_len = (is_neg ? 1 : 0) + (prefix_hex ? 2 : 0);
    int total = len + pre_len;
    int pad = width > total ? width - total : 0;

    if (!left_align && !zero_pad) fout_pad(o, ' ', pad);
    if (is_neg) fout_ch(o, '-');
    if (prefix_hex) {
        fout_ch(o, '0');
        fout_ch(o, upper ? 'X' : 'x');
    }
    if (!left_align && zero_pad) fout_pad(o, '0', pad);
    while (len > 0) {
        fout_ch(o, tmp[--len]);
    }
    if (left_align) fout_pad(o, ' ', pad);
}

static int format_core(struct fmt_out *o, const char *fmt, va_list ap) {
    if (!fmt) return 0;
    for (size_t i = 0; fmt[i] != '\0'; i++) {
        if (fmt[i] != '%') {
            fout_ch(o, fmt[i]);
            continue;
        }
        i++;
        if (fmt[i] == '\0') break;
        int left_align = 0;
        int zero_pad = 0;
        while (fmt[i] == '-' || fmt[i] == '0' || fmt[i] == '+') {
            if (fmt[i] == '-') left_align = 1;
            else if (fmt[i] == '0') zero_pad = 1;
            i++;
        }
        int width = 0;
        if (fmt[i] == '*') {
            width = va_arg(ap, int);
            if (width < 0) {
                left_align = 1;
                width = -width;
            }
            i++;
        } else {
            while (fmt[i] >= '0' && fmt[i] <= '9') {
                width = width * 10 + (fmt[i] - '0');
                i++;
            }
        }
        int has_prec = 0;
        int prec = 0;
        if (fmt[i] == '.') {
            has_prec = 1;
            i++;
            if (fmt[i] == '*') {
                prec = va_arg(ap, int);
                i++;
            } else {
                while (fmt[i] >= '0' && fmt[i] <= '9') {
                    prec = prec * 10 + (fmt[i] - '0');
                    i++;
                }
            }
        }
        int lcount = 0;
        while (fmt[i] == 'l' || fmt[i] == 'z') {
            lcount++;
            i++;
        }
        char spec = fmt[i];
        if (spec == '\0') break;
        if (spec == '%') {
            fout_ch(o, '%');
        } else if (spec == 'c') {
            char ch = (char)va_arg(ap, int);
            int pad = width > 1 ? width - 1 : 0;
            if (!left_align) fout_pad(o, ' ', pad);
            fout_ch(o, ch);
            if (left_align) fout_pad(o, ' ', pad);
        } else if (spec == 's') {
            fout_str(o, va_arg(ap, const char *), width, left_align, has_prec, prec);
        } else if (spec == 'd' || spec == 'i') {
            int64_t v = (lcount >= 1) ? va_arg(ap, long) : (int64_t)va_arg(ap, int);
            int neg = v < 0;
            uint64_t mag = neg ? ((uint64_t)(-(v + 1)) + 1ULL) : (uint64_t)v;
            fout_num(o, mag, 10, neg, 0, 0, width, left_align, zero_pad);
        } else if (spec == 'u' || spec == 'x' || spec == 'X' || spec == 'o') {
            uint64_t v = (lcount >= 1) ? va_arg(ap, unsigned long) : (uint64_t)va_arg(ap, unsigned int);
            uint32_t base = (spec == 'u') ? 10 : ((spec == 'o') ? 8 : 16);
            fout_num(o, v, base, 0, spec == 'X', 0, width, left_align, zero_pad);
        } else if (spec == 'p') {
            uint64_t v = (uint64_t)(uintptr_t)va_arg(ap, void *);
            fout_num(o, v, 16, 0, 0, 1, width, left_align, zero_pad);
        } else {
            fout_ch(o, '%');
            fout_ch(o, spec);
        }
    }
    if (!o->stream && o->dst && o->cap > 0) {
        size_t end = o->pos < o->cap ? o->pos : o->cap - 1;
        o->dst[end] = '\0';
    }
    return (int)o->pos;
}

int vsnprintf(char *str, size_t size, const char *fmt, va_list ap) {
    struct fmt_out o = { str, size, 0, NULL };
    return format_core(&o, fmt, ap);
}

int snprintf(char *str, size_t size, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(str, size, fmt, ap);
    va_end(ap);
    return r;
}

int vsprintf(char *str, const char *fmt, va_list ap) {
    return vsnprintf(str, 0x7FFFFFFFU, fmt, ap);
}

int sprintf(char *str, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vsprintf(str, fmt, ap);
    va_end(ap);
    return r;
}

int vfprintf(FILE *stream, const char *fmt, va_list ap) {
    char buf[1024];
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    if (n >= 0 && (size_t)n < sizeof(buf)) {
        fwrite(buf, 1, (size_t)n, stream);
        va_end(ap2);
        return n;
    }
    struct fmt_out o = { NULL, 0, 0, stream };
    int r = format_core(&o, fmt, ap2);
    va_end(ap2);
    return r;
}

int fprintf(FILE *stream, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vfprintf(stream, fmt, ap);
    va_end(ap);
    return r;
}

int vprintf(const char *fmt, va_list ap) {
    return vfprintf(stdout, fmt, ap);
}

int printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int r = vfprintf(stdout, fmt, ap);
    va_end(ap);
    return r;
}

int sscanf(const char *str, const char *fmt, ...) {
    if (!str || !fmt) return 0;
    va_list ap;
    va_start(ap, fmt);
    int matched = 0;
    const char *s = str;
    const char *f = fmt;
    while (*f && *s) {
        if (isspace((unsigned char)*f)) {
            while (isspace((unsigned char)*s)) s++;
            f++;
            continue;
        }
        if (*f != '%') {
            if (*s != *f) break;
            s++;
            f++;
            continue;
        }
        f++;
        if (*f == 'd') {
            while (isspace((unsigned char)*s)) s++;
            char *end = NULL;
            long v = strtol(s, &end, 10);
            if (end == s) break;
            *va_arg(ap, int *) = (int)v;
            s = end;
            matched++;
            f++;
        } else if (*f == 'u') {
            while (isspace((unsigned char)*s)) s++;
            char *end = NULL;
            unsigned long v = strtoul(s, &end, 10);
            if (end == s) break;
            *va_arg(ap, unsigned int *) = (unsigned int)v;
            s = end;
            matched++;
            f++;
        } else if (*f == 's') {
            while (isspace((unsigned char)*s)) s++;
            char *out = va_arg(ap, char *);
            int cnt = 0;
            while (*s && !isspace((unsigned char)*s)) {
                *out++ = *s++;
                cnt++;
            }
            *out = '\0';
            if (cnt == 0) break;
            matched++;
            f++;
        } else {
            break;
        }
    }
    va_end(ap);
    return matched;
}

int fflush(FILE *stream) {
    (void)stream;
    return 0;
}

int fseek(FILE *stream, long offset, int whence) {
    if (!stream) return -1;
    stream->ungetc_buf = -1;
    stream->eof = 0;
    return lseek(stream->fd, offset, whence) < 0 ? -1 : 0;
}

long ftell(FILE *stream) {
    if (!stream) return -1;
    off_t pos = lseek(stream->fd, 0, SEEK_CUR);
    if (pos >= 0 && stream->ungetc_buf >= 0) pos--;
    return (long)pos;
}

void rewind(FILE *stream) {
    if (stream) {
        fseek(stream, 0, SEEK_SET);
        stream->err = 0;
    }
}

int feof(FILE *stream) {
    return stream ? stream->eof : 0;
}

int ferror(FILE *stream) {
    return stream ? stream->err : 0;
}

void clearerr(FILE *stream) {
    if (stream) {
        stream->eof = 0;
        stream->err = 0;
    }
}

void perror(const char *s) {
    if (s && s[0]) {
        fprintf(stderr, "%s: %s\n", s, strerror(errno));
    } else {
        fprintf(stderr, "%s\n", strerror(errno));
    }
}

int fileno(FILE *stream) {
    return stream ? stream->fd : -1;
}

int remove(const char *pathname) {
    if (unlink(pathname) == 0) return 0;
    return rmdir(pathname);
}

int rename(const char *oldpath, const char *newpath) {
    return __sys_rename(oldpath, newpath);
}
