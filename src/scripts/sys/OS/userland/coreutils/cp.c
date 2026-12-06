#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>

static int copy_file(const char *src, const char *dst, mode_t mode) {
    int in = open(src, O_RDONLY);
    if (in < 0) {
        perror(src);
        return 1;
    }
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, mode ? mode : 0644);
    if (out < 0) {
        perror(dst);
        close(in);
        return 1;
    }
    char buf[2048];
    ssize_t n;
    while ((n = read(in, buf, sizeof(buf))) > 0) {
        if (write(out, buf, (size_t)n) != n) {
            perror(dst);
            close(in);
            close(out);
            return 1;
        }
    }
    close(in);
    close(out);
    return 0;
}

static int copy_path(const char *src, const char *dst, int recursive) {
    struct stat st;
    if (stat(src, &st) != 0) {
        perror(src);
        return 1;
    }
    if (S_ISDIR(st.st_type)) {
        if (!recursive) {
            fprintf(stderr, "cp: omitting directory '%s'\n", src);
            return 1;
        }
        mkdir(dst, st.st_mode);
        DIR *d = opendir(src);
        if (!d) {
            perror(src);
            return 1;
        }
        struct dirent *de;
        int rc = 0;
        while ((de = readdir(d)) != NULL) {
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
            char ssub[512];
            char dsub[512];
            snprintf(ssub, sizeof(ssub), "%s/%s", src, de->d_name);
            snprintf(dsub, sizeof(dsub), "%s/%s", dst, de->d_name);
            rc |= copy_path(ssub, dsub, recursive);
        }
        closedir(d);
        return rc;
    }
    return copy_file(src, dst, st.st_mode);
}

int main(int argc, char **argv) {
    int recursive = 0;
    const char *args[64];
    int n = 0;
    for (int i = 1; i < argc && n < 64; i++) {
        if (strcmp(argv[i], "-r") == 0 || strcmp(argv[i], "-R") == 0) {
            recursive = 1;
        } else {
            args[n++] = argv[i];
        }
    }
    if (n < 2) {
        fprintf(stderr, "usage: cp [-r] src... dst\n");
        return 1;
    }
    const char *dst = args[n - 1];
    struct stat dst_st;
    int dst_is_dir = (stat(dst, &dst_st) == 0 && S_ISDIR(dst_st.st_type));
    int rc = 0;
    for (int i = 0; i < n - 1; i++) {
        if (dst_is_dir) {
            const char *base = strrchr(args[i], '/');
            base = base ? base + 1 : args[i];
            char target[512];
            snprintf(target, sizeof(target), "%s/%s", strcmp(dst, "/") == 0 ? "" : dst, base);
            rc |= copy_path(args[i], target, recursive);
        } else {
            rc |= copy_path(args[i], dst, recursive);
        }
    }
    return rc;
}
