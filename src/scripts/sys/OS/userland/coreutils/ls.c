#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

static int cmp_str(const void *a, const void *b) {
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static void list_one(const char *path, int long_fmt, int show_all, int multi) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        perror(path);
        return;
    }
    if (!S_ISDIR(st.st_type)) {
        if (long_fmt) {
            printf("-%04o %3u %5u %5u %8lu %s\n", st.st_mode & 07777, st.st_nlink, st.st_uid, st.st_gid, (unsigned long)st.st_size, path);
        } else {
            printf("%s\n", path);
        }
        return;
    }
    if (multi) {
        printf("%s:\n", path);
    }
    DIR *d = opendir(path);
    if (!d) {
        perror(path);
        return;
    }
    char *names[256];
    size_t count = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && count < 256) {
        if (!show_all && de->d_name[0] == '.') continue;
        names[count++] = strdup(de->d_name);
    }
    closedir(d);
    qsort(names, count, sizeof(char *), cmp_str);
    for (size_t i = 0; i < count; i++) {
        if (long_fmt) {
            char full[512];
            snprintf(full, sizeof(full), "%s/%s", strcmp(path, "/") == 0 ? "" : path, names[i]);
            struct stat fst;
            if (lstat(full, &fst) == 0) {
                char tc = S_ISDIR(fst.st_type) ? 'd' : (S_ISLNK(fst.st_type) ? 'l' : (S_ISCHR(fst.st_type) ? 'c' : '-'));
                printf("%c%04o %3u %5u %5u %8lu %s\n", tc, fst.st_mode & 07777, fst.st_nlink, fst.st_uid, fst.st_gid, (unsigned long)fst.st_size, names[i]);
            } else {
                printf("%s\n", names[i]);
            }
        } else {
            printf("%s  ", names[i]);
        }
        free(names[i]);
    }
    if (!long_fmt && count > 0) {
        putchar('\n');
    }
}

int main(int argc, char **argv) {
    int long_fmt = 0;
    int show_all = 0;
    int first_path = argc;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') {
            for (size_t j = 1; argv[i][j]; j++) {
                if (argv[i][j] == 'l') long_fmt = 1;
                else if (argv[i][j] == 'a') show_all = 1;
                else if (argv[i][j] == '1') long_fmt = 0;
            }
        } else if (first_path == argc) {
            first_path = i;
        }
    }
    int npaths = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-' || argv[i][1] == '\0') npaths++;
    }
    if (npaths == 0) {
        list_one(".", long_fmt, show_all, 0);
        return 0;
    }
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-' || argv[i][1] == '\0') {
            list_one(argv[i], long_fmt, show_all, npaths > 1);
        }
    }
    return 0;
}
