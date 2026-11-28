#include "shell.h"

void history_init(History *hist) {
    hist->count   = 0;
    hist->current = 0;
    for (int i = 0; i < OS_SHELL_HISTORY_SIZE; i++) {
        hist->commands[i] = NULL;
    }
}

void history_add(History *hist, const char *cmd) {
    if (!cmd || cmd[0] == '\0') return;
    if (hist->count > 0 && strcmp(hist->commands[hist->count - 1], cmd) == 0) {
        hist->current = hist->count;
        return;
    }
    if (hist->count == OS_SHELL_HISTORY_SIZE) {
        free(hist->commands[0]);
        for (int i = 0; i < OS_SHELL_HISTORY_SIZE - 1; i++) {
            hist->commands[i] = hist->commands[i + 1];
        }
        hist->count--;
    }
    hist->commands[hist->count++] = strdup(cmd);
    hist->current = hist->count;
}

void history_free(History *hist) {
    for (int i = 0; i < hist->count; i++) {
        free(hist->commands[i]);
        hist->commands[i] = NULL;
    }
    hist->count   = 0;
    hist->current = 0;
}

void history_print(const History *hist) {
    for (int i = 0; i < hist->count; i++) {
        printf("%4d  %s\n", i + 1, hist->commands[i]);
    }
}

static void enable_raw_mode(struct termios *orig) {
    struct termios raw;
    tcgetattr(STDIN_FILENO, orig);
    raw = *orig;
    raw.c_lflag &= (tcflag_t)~(ECHO | ICANON | ISIG);
    raw.c_iflag &= (tcflag_t)~(IXON);
    raw.c_cc[VMIN]  = 1;
    raw.c_cc[VTIME] = 0;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
}

static void disable_raw_mode(const struct termios *orig) {
    tcsetattr(STDIN_FILENO, TCSAFLUSH, orig);
}

static void write_all(int fd, const void *data, size_t len) {
    const char *p = (const char *)data;
    size_t off = 0;
    while (off < len) {
        ssize_t w = write(fd, p + off, len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            break;
        }
        off += (size_t)w;
    }
}

static void refresh_line(const char *prompt, size_t prompt_vis_len,
                         const char *buf, size_t len, size_t cursor) {
    (void)prompt_vis_len;
    write_all(STDOUT_FILENO, "\r\033[2K", 5);
    write_all(STDOUT_FILENO, prompt, strlen(prompt));
    write_all(STDOUT_FILENO, buf, len);
    if (cursor < len) {
        char move[32];
        int n = snprintf(move, sizeof(move), "\033[%zuD", len - cursor);
        if (n > 0) write_all(STDOUT_FILENO, move, (size_t)n);
    }
}

static void handle_tab_completion(char **buf_ptr, size_t *cap_ptr, size_t *len_ptr,
                                  size_t *cursor_ptr, const char *prompt,
                                  size_t prompt_vis_len) {
    char *buf = *buf_ptr;
    size_t cursor = *cursor_ptr;

    /* Find start of token at cursor */
    size_t start = cursor;
    while (start > 0 && buf[start - 1] != ' ' && buf[start - 1] != '\t') {
        start--;
    }
    size_t prefix_len = cursor - start;
    char *prefix = malloc(prefix_len + 1);
    if (!prefix) return;
    memcpy(prefix, buf + start, prefix_len);
    prefix[prefix_len] = '\0';

    int is_first_word = 1;
    for (size_t i = 0; i < start; i++) {
        if (buf[i] != ' ' && buf[i] != '\t') {
            is_first_word = 0;
            break;
        }
    }

    size_t mcap = 32, mcount = 0;
    char **matches = malloc(mcap * sizeof(char *));
    if (!matches) {
        free(prefix);
        return;
    }

    if (is_first_word) {
        const BuiltinEntry *tbl = builtins_table();
        for (size_t i = 0; tbl[i].name != NULL; i++) {
            if (strncmp(tbl[i].name, prefix, prefix_len) == 0) {
                if (mcount == mcap) {
                    mcap *= 2;
                    matches = realloc(matches, mcap * sizeof(char *));
                }
                matches[mcount++] = strdup(tbl[i].name);
            }
        }
    }

    DIR *dir = opendir(".");
    if (dir) {
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL) {
            if (ent->d_name[0] == '.' && prefix_len == 0) continue;
            if (strncmp(ent->d_name, prefix, prefix_len) == 0) {
                if (mcount == mcap) {
                    mcap *= 2;
                    matches = realloc(matches, mcap * sizeof(char *));
                }
                struct stat st;
                int is_dir = (stat(ent->d_name, &st) == 0 && S_ISDIR(st.st_mode));
                size_t nlen = strlen(ent->d_name);
                char *cand = malloc(nlen + (is_dir ? 2 : 1));
                if (cand) {
                    memcpy(cand, ent->d_name, nlen);
                    if (is_dir) {
                        cand[nlen] = '/';
                        cand[nlen + 1] = '\0';
                    } else {
                        cand[nlen] = '\0';
                    }
                    matches[mcount++] = cand;
                }
            }
        }
        closedir(dir);
    }

    if (mcount == 1) {
        const char *m = matches[0];
        size_t add_len = strlen(m) - prefix_len;
        while (*len_ptr + add_len + 2 >= *cap_ptr) {
            *cap_ptr *= 2;
            *buf_ptr = realloc(*buf_ptr, *cap_ptr);
        }
        buf = *buf_ptr;
        memmove(buf + cursor + add_len, buf + cursor, *len_ptr - cursor + 1);
        memcpy(buf + cursor, m + prefix_len, add_len);
        *len_ptr += add_len;
        *cursor_ptr += add_len;
        refresh_line(prompt, prompt_vis_len, buf, *len_ptr, *cursor_ptr);
    } else if (mcount > 1) {
        /* Complete longest common prefix first */
        size_t lcp = strlen(matches[0]);
        for (size_t i = 1; i < mcount; i++) {
            size_t j = 0;
            while (j < lcp && matches[i][j] && matches[0][j] == matches[i][j]) j++;
            lcp = j;
        }
        if (lcp > prefix_len) {
            size_t add_len = lcp - prefix_len;
            while (*len_ptr + add_len + 2 >= *cap_ptr) {
                *cap_ptr *= 2;
                *buf_ptr = realloc(*buf_ptr, *cap_ptr);
            }
            buf = *buf_ptr;
            memmove(buf + cursor + add_len, buf + cursor, *len_ptr - cursor + 1);
            memcpy(buf + cursor, matches[0] + prefix_len, add_len);
            *len_ptr += add_len;
            *cursor_ptr += add_len;
            refresh_line(prompt, prompt_vis_len, buf, *len_ptr, *cursor_ptr);
        } else {
            write_all(STDOUT_FILENO, "\n", 1);
            for (size_t i = 0; i < mcount; i++) {
                write_all(STDOUT_FILENO, matches[i], strlen(matches[i]));
                write_all(STDOUT_FILENO, "  ", 2);
            }
            write_all(STDOUT_FILENO, "\n", 1);
            refresh_line(prompt, prompt_vis_len, buf, *len_ptr, *cursor_ptr);
        }
    }

    for (size_t i = 0; i < mcount; i++) free(matches[i]);
    free(matches);
    free(prefix);
}

char *read_input_tty(History *hist, const char *prompt, size_t prompt_vis_len) {
    struct termios orig;
    enable_raw_mode(&orig);

    size_t cap = 256, len = 0, cursor = 0;
    char *buf = malloc(cap);
    if (!buf) {
        disable_raw_mode(&orig);
        return NULL;
    }
    buf[0] = '\0';

    while (1) {
        char c = 0;
        ssize_t n = read(STDIN_FILENO, &c, 1);
        if (n <= 0) {
            disable_raw_mode(&orig);
            if (len == 0) {
                free(buf);
                return NULL;
            }
            break;
        }

        if (c == '\n' || c == '\r') {
            write_all(STDOUT_FILENO, "\n", 1);
            break;
        } else if (c == 4) { /* Ctrl+D */
            if (len == 0) {
                disable_raw_mode(&orig);
                free(buf);
                return NULL;
            }
        } else if (c == 3) { /* Ctrl+C */
            write_all(STDOUT_FILENO, "^C\n", 3);
            buf[0] = '\0';
            disable_raw_mode(&orig);
            return buf;
        } else if (c == 127 || c == '\b') { /* Backspace */
            if (cursor > 0) {
                memmove(buf + cursor - 1, buf + cursor, len - cursor + 1);
                cursor--;
                len--;
                refresh_line(prompt, prompt_vis_len, buf, len, cursor);
            }
        } else if (c == '\t') { /* Tab completion */
            handle_tab_completion(&buf, &cap, &len, &cursor, prompt, prompt_vis_len);
        } else if (c == '\033') {
            char seq[2];
            if (read(STDIN_FILENO, &seq[0], 1) <= 0) continue;
            if (read(STDIN_FILENO, &seq[1], 1) <= 0) continue;
            if (seq[0] == '[') {
                if (seq[1] == 'A' && hist->current > 0) {
                    hist->current--;
                    size_t hlen = strlen(hist->commands[hist->current]);
                    if (hlen + 1 >= cap) {
                        cap = hlen + 64;
                        buf = realloc(buf, cap);
                    }
                    memcpy(buf, hist->commands[hist->current], hlen + 1);
                    len = cursor = hlen;
                    refresh_line(prompt, prompt_vis_len, buf, len, cursor);
                } else if (seq[1] == 'B') {
                    if (hist->current < hist->count - 1) {
                        hist->current++;
                        size_t hlen = strlen(hist->commands[hist->current]);
                        if (hlen + 1 >= cap) {
                            cap = hlen + 64;
                            buf = realloc(buf, cap);
                        }
                        memcpy(buf, hist->commands[hist->current], hlen + 1);
                        len = cursor = hlen;
                    } else {
                        hist->current = hist->count;
                        buf[0] = '\0';
                        len = cursor = 0;
                    }
                    refresh_line(prompt, prompt_vis_len, buf, len, cursor);
                } else if (seq[1] == 'C' && cursor < len) {
                    cursor++;
                    refresh_line(prompt, prompt_vis_len, buf, len, cursor);
                } else if (seq[1] == 'D' && cursor > 0) {
                    cursor--;
                    refresh_line(prompt, prompt_vis_len, buf, len, cursor);
                }
            }
        } else if ((unsigned char)c >= 32) {
            if (len + 2 >= cap) {
                cap *= 2;
                char *nb = realloc(buf, cap);
                if (!nb) break;
                buf = nb;
            }
            memmove(buf + cursor + 1, buf + cursor, len - cursor + 1);
            buf[cursor] = c;
            cursor++;
            len++;
            if (cursor == len) {
                write_all(STDOUT_FILENO, &c, 1);
            } else {
                refresh_line(prompt, prompt_vis_len, buf, len, cursor);
            }
        }
    }

    disable_raw_mode(&orig);
    buf[len] = '\0';
    return buf;
}

char *read_input_plain(void) {
    char *line = NULL;
    size_t cap = 0;
    ssize_t len = getline(&line, &cap, stdin);
    if (len == -1) {
        free(line);
        return NULL;
    }
    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
        line[--len] = '\0';
    }
    return line;
}
