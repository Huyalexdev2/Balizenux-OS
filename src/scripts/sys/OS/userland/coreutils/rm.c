#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

static int remove_path(const char *path, int recursive, int force) {
    struct stat st;
    if (lstat(path, &st) != 0) {
        if (!force) perror(path);
        return force ? 0 : 1;
    }
    if (S_ISDIR(st.st_type)) {
        if (!recursive) {
            fprintf(stderr, "rm: cannot remove '%s': Is a directory\n", path);
            return 1;
        }
        DIR *d = opendir(path);
        if (!d) {
            if (!force) perror(path);
            return 1;
        }
        struct dirent *de;
        int rc = 0;
        while ((de = readdir(d)) != NULL) {
            if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
            char sub[512];
            snprintf(sub, sizeof(sub), "%s/%s", strcmp(path, "/") == 0 ? "" : path, de->d_name);
            rc |= remove_path(sub, recursive, force);
        }
        closedir(d);
        if (rmdir(path) != 0) {
            if (!force) perror(path);
            rc = 1;
        }
        return rc;
    }
    if (unlink(path) != 0) {
        if (!force) perror(path);
        return 1;
    }
    return 0;
}

int main(int argc, char **argv) {
    int recursive = 0;
    int force = 0;
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') {
            for (size_t j = 1; argv[i][j]; j++) {
                if (argv[i][j] == 'r' || argv[i][j] == 'R') recursive = 1;
                else if (argv[i][j] == 'f') force = 1;
            }
        } else {
            rc |= remove_path(argv[i], recursive, force);
        }
    }
    return rc;
}
