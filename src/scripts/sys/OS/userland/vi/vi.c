#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <ctype.h>

#define MAX_LINES 2048
#define SCREEN_ROWS 24
#define SCREEN_COLS 80

enum vi_mode {
    MODE_NORMAL = 0,
    MODE_INSERT,
    MODE_CMD
};

static char *lines[MAX_LINES];
static int num_lines = 0;
static int cur_row = 0;
static int cur_col = 0;
static int top_row = 0;
static int left_col = 0;
static int dirty = 0;
static enum vi_mode mode = MODE_NORMAL;
static char filename[256] = "";
static char status_msg[128] = "";
static char cmd_buf[128] = "";
static int cmd_len = 0;
static struct termios orig_term;
static int term_saved = 0;

static void term_restore(void) {
    if (term_saved) {
        tcsetattr(0, TCSANOW, &orig_term);
    }
}

static void term_raw(void) {
    if (tcgetattr(0, &orig_term) == 0) {
        term_saved = 1;
    }
    struct termios raw = orig_term;
    raw.c_lflag &= ~(ICANON | ECHO);
    tcsetattr(0, TCSANOW, &raw);
}

static void init_empty(void) {
    for (int i = 0; i < MAX_LINES; i++) {
        lines[i] = NULL;
    }
    lines[0] = strdup("");
    num_lines = lines[0] ? 1 : 0;
    cur_row = 0;
    cur_col = 0;
    top_row = 0;
    left_col = 0;
}

static void load_file(const char *path) {
    init_empty();
    if (!path || !path[0]) return;
    strncpy(filename, path, sizeof(filename) - 1);
    filename[sizeof(filename) - 1] = '\0';
    FILE *fp = fopen(path, "r");
    if (!fp) {
        snprintf(status_msg, sizeof(status_msg), "\"%s\" [New File]", path);
        return;
    }
    if (lines[0]) {
        free(lines[0]);
        lines[0] = NULL;
    }
    char buf[1024];
    num_lines = 0;
    while (fgets(buf, sizeof(buf), fp) && num_lines < MAX_LINES) {
        size_t l = strlen(buf);
        while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) {
            buf[--l] = '\0';
        }
        char *dup = strdup(buf);
        if (!dup) break;
        lines[num_lines++] = dup;
    }
    fclose(fp);
    if (num_lines == 0) {
        lines[0] = strdup("");
        num_lines = lines[0] ? 1 : 0;
    }
    snprintf(status_msg, sizeof(status_msg), "\"%s\" %dL", path, num_lines);
}

static int save_file(const char *path) {
    if (!path || !path[0]) {
        strcpy(status_msg, "No file name");
        return -1;
    }
    FILE *fp = fopen(path, "w");
    if (!fp) {
        strcpy(status_msg, "Cannot open file for writing");
        return -1;
    }
    for (int i = 0; i < num_lines; i++) {
        if (lines[i]) {
            fputs(lines[i], fp);
        }
        fputc('\n', fp);
    }
    fclose(fp);
    dirty = 0;
    strncpy(filename, path, sizeof(filename) - 1);
    filename[sizeof(filename) - 1] = '\0';
    snprintf(status_msg, sizeof(status_msg), "\"%s\" %dL written", path, num_lines);
    return 0;
}

static void clamp_cursor(void) {
    int view_rows = SCREEN_ROWS - 1;
    int view_cols = SCREEN_COLS - 1;
    if (view_rows < 1) view_rows = 1;
    if (view_cols < 1) view_cols = 1;

    if (num_lines <= 0) {
        lines[0] = strdup("");
        num_lines = lines[0] ? 1 : 0;
        if (num_lines <= 0) return;
    }
    if (cur_row < 0) cur_row = 0;
    if (cur_row >= num_lines) cur_row = num_lines - 1;
    if (!lines[cur_row]) {
        lines[cur_row] = strdup("");
        if (!lines[cur_row]) return;
    }
    int len = (int)strlen(lines[cur_row]);
    int max_c = (mode == MODE_INSERT) ? len : (len > 0 ? len - 1 : 0);
    if (cur_col < 0) cur_col = 0;
    if (cur_col > max_c) cur_col = max_c;

    if (top_row < 0) top_row = 0;
    if (cur_row < top_row) top_row = cur_row;
    if (cur_row >= top_row + view_rows) top_row = cur_row - view_rows + 1;

    if (left_col < 0) left_col = 0;
    if (cur_col < left_col) left_col = cur_col;
    if (cur_col >= left_col + view_cols) left_col = cur_col - view_cols + 1;
}

static void insert_char_at(int r, int c, char ch) {
    if (r < 0 || r >= num_lines || !lines[r]) return;
    int len = (int)strlen(lines[r]);
    if (c < 0) c = 0;
    if (c > len) c = len;
    char *nl = (char *)malloc((size_t)len + 2);
    if (!nl) return;
    memcpy(nl, lines[r], (size_t)c);
    nl[c] = ch;
    memcpy(nl + c + 1, lines[r] + c, (size_t)(len - c + 1));
    free(lines[r]);
    lines[r] = nl;
    dirty = 1;
}

static void delete_char_at(int r, int c) {
    if (r < 0 || r >= num_lines || !lines[r]) return;
    int len = (int)strlen(lines[r]);
    if (c < 0 || c >= len) return;
    memmove(lines[r] + c, lines[r] + c + 1, (size_t)(len - c));
    dirty = 1;
}

static void split_line(int r, int c) {
    if (num_lines >= MAX_LINES || r < 0 || r >= num_lines || !lines[r]) return;
    int len = (int)strlen(lines[r]);
    if (c < 0) c = 0;
    if (c > len) c = len;
    char *tail = strdup(lines[r] + c);
    if (!tail) return;
    lines[r][c] = '\0';
    for (int i = num_lines; i > r + 1; i--) {
        lines[i] = lines[i - 1];
    }
    lines[r + 1] = tail;
    num_lines++;
    dirty = 1;
}

static void delete_line(int r) {
    if (num_lines <= 0 || r < 0 || r >= num_lines) return;
    if (num_lines == 1) {
        free(lines[0]);
        lines[0] = strdup("");
        cur_row = 0;
        cur_col = 0;
        dirty = 1;
        return;
    }
    free(lines[r]);
    for (int i = r; i < num_lines - 1; i++) {
        lines[i] = lines[i + 1];
    }
    lines[num_lines - 1] = NULL;
    num_lines--;
    if (cur_row >= num_lines) cur_row = num_lines - 1;
    dirty = 1;
}

static void render(void) {
    clamp_cursor();
    printf("\033[?25l\033[H");
    for (int sr = 0; sr < SCREEN_ROWS - 1; sr++) {
        int fr = top_row + sr;
        printf("\033[K");
        if (fr < num_lines && lines[fr]) {
            int len = (int)strlen(lines[fr]);
            if (left_col < len) {
                printf("%.*s", SCREEN_COLS - 1, lines[fr] + left_col);
            }
        } else {
            printf("~");
        }
        printf("\r\n");
    }
    printf("\033[K");
    if (mode == MODE_CMD) {
        printf(":%.*s", SCREEN_COLS - 2, cmd_buf);
    } else {
        char bar[SCREEN_COLS + 1];
        const char *fname = filename[0] ? filename : "[No Name]";
        const char *mstr = (mode == MODE_INSERT) ? " -- INSERT --" : "";
        const char *dstr = dirty ? " [+]" : "";
        int n = snprintf(bar, sizeof(bar), " %-18.18s%s%s  %d,%d (L%d)",
                         fname, dstr, mstr, cur_row + 1, cur_col + 1, num_lines);
        if (n < 0) n = 0;
        if (n > SCREEN_COLS) n = SCREEN_COLS;
        for (int i = n; i < SCREEN_COLS; i++) {
            bar[i] = ' ';
        }
        bar[SCREEN_COLS] = '\0';
        printf("\033[7m%s\033[0m", bar);
    }
    if (mode == MODE_CMD) {
        int col_pos = cmd_len + 2;
        if (col_pos > SCREEN_COLS) col_pos = SCREEN_COLS;
        printf("\033[%d;%dH", SCREEN_ROWS, col_pos);
    } else {
        int disp_r = cur_row - top_row + 1;
        int disp_c = cur_col - left_col + 1;
        if (disp_r < 1) disp_r = 1;
        if (disp_c < 1) disp_c = 1;
        if (disp_c > SCREEN_COLS) disp_c = SCREEN_COLS;
        printf("\033[%d;%dH", disp_r, disp_c);
    }
    printf("\033[?25h");
    fflush(stdout);
}

static int read_key(void) {
    unsigned char c = 0;
    ssize_t n = read(0, &c, 1);
    if (n <= 0) return -1;
    return (int)c;
}

static int run_cmd(void) {
    char *p = cmd_buf;
    while (*p == ' ') p++;
    if (strcmp(p, "q") == 0) {
        if (dirty) {
            strcpy(status_msg, "No write since last change (add ! to override)");
            return 0;
        }
        return 1;
    }
    if (strcmp(p, "q!") == 0) {
        return 1;
    }
    if (strcmp(p, "w") == 0) {
        save_file(filename);
        return 0;
    }
    if (strncmp(p, "w ", 2) == 0) {
        char *target = p + 2;
        while (*target == ' ') target++;
        save_file(target);
        return 0;
    }
    if (strcmp(p, "wq") == 0 || strcmp(p, "x") == 0) {
        if (save_file(filename) == 0) return 1;
        return 0;
    }
    if (isdigit((unsigned char)p[0])) {
        int ln = atoi(p);
        if (ln >= 1 && ln <= num_lines) {
            cur_row = ln - 1;
            cur_col = 0;
        }
        return 0;
    }
    snprintf(status_msg, sizeof(status_msg), "Not an editor command: %s", p);
    return 0;
}

int main(int argc, char **argv) {
    if (argc > 1) {
        load_file(argv[1]);
    } else {
        init_empty();
    }

    term_raw();
    printf("\033[2J\033[H");
    int prev_d = 0;
    int esc_bracket = 0;
    int running = 1;

    while (running) {
        render();
        int k = read_key();
        if (k < 0) break;

        if (esc_bracket == 1) {
            esc_bracket = 0;
            if (k == '[') {
                esc_bracket = 2;
                continue;
            }
            if (mode == MODE_INSERT) {
                mode = MODE_NORMAL;
                if (cur_col > 0) cur_col--;
            } else if (mode == MODE_CMD) {
                mode = MODE_NORMAL;
                cmd_len = 0;
                cmd_buf[0] = '\0';
            }
            continue;
        }

        if (esc_bracket == 2) {
            esc_bracket = 0;
            if (k == 'A') k = 1000;
            else if (k == 'B') k = 1001;
            else if (k == 'C') k = 1002;
            else if (k == 'D') k = 1003;
            else continue;
        }

        if (mode == MODE_CMD) {
            if (k == '\n' || k == '\r') {
                mode = MODE_NORMAL;
                if (run_cmd()) running = 0;
                cmd_len = 0;
                cmd_buf[0] = '\0';
            } else if (k == '\033') {
                esc_bracket = 1;
            } else if (k == '\b' || k == 0x7F) {
                if (cmd_len > 0) {
                    cmd_buf[--cmd_len] = '\0';
                } else {
                    mode = MODE_NORMAL;
                }
            } else if (k >= 0x20 && k <= 0x7E && cmd_len < 120) {
                cmd_buf[cmd_len++] = (char)k;
                cmd_buf[cmd_len] = '\0';
            }
            continue;
        }

        if (mode == MODE_INSERT) {
            clamp_cursor();
            if (k == '\033') {
                esc_bracket = 1;
            } else if (k == '\n' || k == '\r') {
                split_line(cur_row, cur_col);
                cur_row++;
                cur_col = 0;
            } else if (k == '\b' || k == 0x7F) {
                if (cur_col > 0) {
                    cur_col--;
                    delete_char_at(cur_row, cur_col);
                } else if (cur_row > 0 && lines[cur_row - 1] && lines[cur_row]) {
                    int prev_len = (int)strlen(lines[cur_row - 1]);
                    char *joined = (char *)malloc((size_t)prev_len + strlen(lines[cur_row]) + 1);
                    if (joined) {
                        strcpy(joined, lines[cur_row - 1]);
                        strcat(joined, lines[cur_row]);
                        free(lines[cur_row - 1]);
                        lines[cur_row - 1] = joined;
                        int target_row = cur_row - 1;
                        delete_line(cur_row);
                        cur_row = target_row;
                        cur_col = prev_len;
                    }
                }
            } else if (k == 1000) {
                cur_row--;
            } else if (k == 1001) {
                cur_row++;
            } else if (k == 1002) {
                cur_col++;
            } else if (k == 1003) {
                cur_col--;
            } else if (k >= 0x20 && k <= 0x7E) {
                insert_char_at(cur_row, cur_col, (char)k);
                cur_col++;
            }
            continue;
        }

        status_msg[0] = '\0';
        if (k == 'd') {
            if (prev_d) {
                delete_line(cur_row);
                prev_d = 0;
            } else {
                prev_d = 1;
            }
            continue;
        }
        prev_d = 0;

        clamp_cursor();
        if (k == 'h' || k == 1003) cur_col--;
        else if (k == 'l' || k == 1002) cur_col++;
        else if (k == 'j' || k == 1001) cur_row++;
        else if (k == 'k' || k == 1000) cur_row--;
        else if (k == '0') cur_col = 0;
        else if (k == '$') cur_col = lines[cur_row] ? (int)strlen(lines[cur_row]) : 0;
        else if (k == 'g') cur_row = 0;
        else if (k == 'G') cur_row = num_lines - 1;
        else if (k == 'w') {
            const char *s = lines[cur_row] ? lines[cur_row] : "";
            while (s[cur_col] && !isspace((unsigned char)s[cur_col])) cur_col++;
            while (s[cur_col] && isspace((unsigned char)s[cur_col])) cur_col++;
        } else if (k == 'b') {
            const char *s = lines[cur_row] ? lines[cur_row] : "";
            if (cur_col > 0) cur_col--;
            while (cur_col > 0 && isspace((unsigned char)s[cur_col])) cur_col--;
            while (cur_col > 0 && !isspace((unsigned char)s[cur_col - 1])) cur_col--;
        } else if (k == 'x') {
            delete_char_at(cur_row, cur_col);
        } else if (k == 'i') {
            mode = MODE_INSERT;
        } else if (k == 'I') {
            cur_col = 0;
            mode = MODE_INSERT;
        } else if (k == 'a') {
            if (lines[cur_row] && lines[cur_row][0] != '\0') cur_col++;
            mode = MODE_INSERT;
        } else if (k == 'A') {
            cur_col = lines[cur_row] ? (int)strlen(lines[cur_row]) : 0;
            mode = MODE_INSERT;
        } else if (k == 'o') {
            split_line(cur_row, lines[cur_row] ? (int)strlen(lines[cur_row]) : 0);
            cur_row++;
            cur_col = 0;
            mode = MODE_INSERT;
        } else if (k == 'O') {
            split_line(cur_row, 0);
            cur_col = 0;
            mode = MODE_INSERT;
        } else if (k == ':') {
            mode = MODE_CMD;
            cmd_len = 0;
            cmd_buf[0] = '\0';
        }
    }

    term_restore();
    printf("\033[2J\033[H");
    fflush(stdout);
    return 0;
}
