#include "shell.h"

typedef enum {
    TOK_WORD,
    TOK_PIPE,
    TOK_REDIR_IN,
    TOK_REDIR_OUT,
    TOK_REDIR_APPEND,
    TOK_AND,
    TOK_OR,
    TOK_SEMI,
    TOK_BG
} TokType;

typedef struct {
    TokType type;
    char   *value;
} Tok;

static int is_space_char(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static int is_operator_start(char c) {
    return c == '|' || c == '<' || c == '>' || c == ';' || c == '&';
}

static char *buf_push(char *buf, size_t *len, size_t *cap, char ch) {
    if (*len + 2 >= *cap) {
        *cap *= 2;
        char *nb = realloc(buf, *cap);
        if (!nb) {
            perror("realloc");
            free(buf);
            return NULL;
        }
        buf = nb;
    }
    buf[(*len)++] = ch;
    return buf;
}

static char *read_word(const char **pp, int *err) {
    const char *s = *pp;
    size_t cap = 64, len = 0;
    char *buf = malloc(cap);
    if (!buf) {
        perror("malloc");
        *err = 1;
        return NULL;
    }

    while (*s && !is_space_char(*s) && !is_operator_start(*s)) {
        if (*s == '\'') {
            s++; /* consume opening ' */
            while (*s && *s != '\'') {
                char ch = (*s == '$') ? OS_SHELL_ESCAPED_DOLLAR : *s;
                buf = buf_push(buf, &len, &cap, ch);
                if (!buf) { *err = 1; return NULL; }
                s++;
            }
            if (*s != '\'') {
                fprintf(stderr, "os-shell: syntax error: unclosed single quote\n");
                free(buf);
                *err = 1;
                return NULL;
            }
            s++; /* consume closing ' */
        } else if (*s == '"') {
            s++; /* consume opening " */
            while (*s && *s != '"') {
                if (*s == '\\' && s[1] != '\0') {
                    char next = s[1];
                    if (next == '"' || next == '\\' || next == '$') {
                        char ch = (next == '$') ? OS_SHELL_ESCAPED_DOLLAR : next;
                        buf = buf_push(buf, &len, &cap, ch);
                        if (!buf) { *err = 1; return NULL; }
                        s += 2;
                        continue;
                    }
                }
                buf = buf_push(buf, &len, &cap, *s);
                if (!buf) { *err = 1; return NULL; }
                s++;
            }
            if (*s != '"') {
                fprintf(stderr, "os-shell: syntax error: unclosed double quote\n");
                free(buf);
                *err = 1;
                return NULL;
            }
            s++; /* consume closing " */
        } else if (*s == '\\') {
            if (s[1] == '\0') {
                fprintf(stderr, "os-shell: syntax error: trailing backslash escape\n");
                free(buf);
                *err = 1;
                return NULL;
            }
            s++;
            char ch = (*s == '$') ? OS_SHELL_ESCAPED_DOLLAR : *s;
            buf = buf_push(buf, &len, &cap, ch);
            if (!buf) { *err = 1; return NULL; }
            s++;
        } else {
            buf = buf_push(buf, &len, &cap, *s);
            if (!buf) { *err = 1; return NULL; }
            s++;
        }
    }

    buf[len] = '\0';
    *pp = s;
    return buf;
}

static Tok *tokenize(const char *input, int *out_count, int *err) {
    size_t cap = 32, count = 0;
    Tok *toks = malloc(cap * sizeof(Tok));
    if (!toks) {
        perror("malloc");
        *err = 1;
        return NULL;
    }

    const char *s = input;
    *err = 0;

    while (*s) {
        while (is_space_char(*s)) s++;
        if (!*s) break;
        if (*s == '#') break; /* comment to end of line */

        Tok t = { TOK_WORD, NULL };
        if (s[0] == '&' && s[1] == '&')      { t.type = TOK_AND;          s += 2; }
        else if (s[0] == '|' && s[1] == '|') { t.type = TOK_OR;           s += 2; }
        else if (s[0] == '>' && s[1] == '>') { t.type = TOK_REDIR_APPEND; s += 2; }
        else if (s[0] == '|')                { t.type = TOK_PIPE;         s += 1; }
        else if (s[0] == '<')                { t.type = TOK_REDIR_IN;     s += 1; }
        else if (s[0] == '>')                { t.type = TOK_REDIR_OUT;    s += 1; }
        else if (s[0] == ';')                { t.type = TOK_SEMI;         s += 1; }
        else if (s[0] == '&')                { t.type = TOK_BG;           s += 1; }
        else {
            t.type = TOK_WORD;
            t.value = read_word(&s, err);
            if (*err) {
                for (size_t i = 0; i < count; i++) {
                    if (toks[i].type == TOK_WORD) free(toks[i].value);
                }
                free(toks);
                *out_count = 0;
                return NULL;
            }
        }

        if (count + 1 >= cap) {
            cap *= 2;
            Tok *nt = realloc(toks, cap * sizeof(Tok));
            if (!nt) {
                perror("realloc");
                if (t.type == TOK_WORD) free(t.value);
                for (size_t i = 0; i < count; i++) {
                    if (toks[i].type == TOK_WORD) free(toks[i].value);
                }
                free(toks);
                *err = 1;
                return NULL;
            }
            toks = nt;
        }
        toks[count++] = t;
    }

    *out_count = (int)count;
    return toks;
}

static Command *new_command(void) {
    Command *c = malloc(sizeof(Command));
    if (!c) {
        perror("malloc");
        exit(EXIT_FAILURE);
    }
    c->argv = malloc(sizeof(char *) * (OS_SHELL_MAX_ARGS + 1));
    if (!c->argv) {
        perror("malloc");
        exit(EXIT_FAILURE);
    }
    c->argc    = 0;
    c->infile  = NULL;
    c->outfile = NULL;
    c->append  = 0;
    c->argv[0] = NULL;
    return c;
}

static void command_add_arg(Command *c, char *word) {
    if (c->argc < OS_SHELL_MAX_ARGS) {
        c->argv[c->argc++] = word;
        c->argv[c->argc]   = NULL;
    } else {
        fprintf(stderr, "os-shell: too many arguments (max %d), ignoring extra\n",
                OS_SHELL_MAX_ARGS);
        free(word);
    }
}

void free_command(Command *cmd) {
    if (!cmd) return;
    for (int i = 0; i < cmd->argc; i++) free(cmd->argv[i]);
    free(cmd->argv);
    free(cmd->infile);
    free(cmd->outfile);
    free(cmd);
}

void free_pipeline(Pipeline *p) {
    if (!p) return;
    for (int i = 0; i < p->count; i++) free_command(p->cmds[i]);
    free(p->cmds);
    free(p);
}

void free_pipelines(Pipeline **pipelines, int count) {
    if (!pipelines) return;
    for (int i = 0; i < count; i++) free_pipeline(pipelines[i]);
    free(pipelines);
}

typedef struct { Command **items; size_t count, cap; } CmdList;
typedef struct { Pipeline **items; size_t count, cap; } PipeList;

static void cmdlist_push(CmdList *l, Command *c) {
    if (l->count + 1 >= l->cap) {
        l->cap = l->cap ? l->cap * 2 : 4;
        l->items = realloc(l->items, l->cap * sizeof(Command *));
    }
    l->items[l->count++] = c;
}

static void pipelist_push(PipeList *l, Pipeline *p) {
    if (l->count + 1 >= l->cap) {
        l->cap = l->cap ? l->cap * 2 : 4;
        l->items = realloc(l->items, l->cap * sizeof(Pipeline *));
    }
    l->items[l->count++] = p;
}

static void finish_pipeline(CmdList *cmds, Command **cur, PipeList *pipelines,
                            int connector, int background) {
    if ((*cur)->argc > 0) {
        cmdlist_push(cmds, *cur);
    } else {
        free_command(*cur);
    }

    Pipeline *p = malloc(sizeof(Pipeline));
    p->cmds       = cmds->items;
    p->count      = (int)cmds->count;
    p->connector  = connector;
    p->background = background;
    pipelist_push(pipelines, p);

    cmds->items = NULL;
    cmds->count = 0;
    cmds->cap   = 0;
    *cur = new_command();
}

Pipeline **parse_input(const char *input, int *out_count) {
    *out_count = 0;
    if (!input) return NULL;

    int ntoks = 0, tok_err = 0;
    Tok *toks = tokenize(input, &ntoks, &tok_err);
    if (tok_err) {
        return NULL;
    }
    if (ntoks == 0) {
        free(toks);
        return NULL;
    }

    PipeList pipelines = {0};
    CmdList cmds = {0};
    Command *cur = new_command();
    int syntax_error = 0;

    for (int i = 0; i < ntoks && !syntax_error; i++) {
        Tok *t = &toks[i];

        switch (t->type) {
        case TOK_WORD:
            command_add_arg(cur, t->value);
            t->value = NULL;
            break;

        case TOK_REDIR_IN:
        case TOK_REDIR_OUT:
        case TOK_REDIR_APPEND:
            if (i + 1 >= ntoks || toks[i + 1].type != TOK_WORD) {
                fprintf(stderr, "os-shell: syntax error: expected filename after redirection\n");
                syntax_error = 1;
                break;
            }
            i++;
            if (t->type == TOK_REDIR_IN) {
                free(cur->infile);
                cur->infile = toks[i].value;
            } else {
                free(cur->outfile);
                cur->outfile = toks[i].value;
                cur->append  = (t->type == TOK_REDIR_APPEND);
            }
            toks[i].value = NULL;
            break;

        case TOK_PIPE:
            if (cur->argc == 0) {
                fprintf(stderr, "os-shell: syntax error near '|'\n");
                syntax_error = 1;
                break;
            }
            cmdlist_push(&cmds, cur);
            cur = new_command();
            break;

        case TOK_BG:
            if (cur->argc == 0 && cmds.count == 0) {
                fprintf(stderr, "os-shell: syntax error near '&'\n");
                syntax_error = 1;
                break;
            }
            if (cmds.count > 0 && cur->argc == 0) {
                fprintf(stderr, "os-shell: syntax error: expected command after '|'\n");
                syntax_error = 1;
                break;
            }
            finish_pipeline(&cmds, &cur, &pipelines, 0, 1);
            break;

        case TOK_AND:
        case TOK_OR:
        case TOK_SEMI:
            if (cur->argc == 0 && cmds.count == 0) {
                fprintf(stderr, "os-shell: syntax error: unexpected '%s'\n",
                        t->type == TOK_AND ? "&&" : t->type == TOK_OR ? "||" : ";");
                syntax_error = 1;
                break;
            }
            if (cmds.count > 0 && cur->argc == 0) {
                fprintf(stderr, "os-shell: syntax error: expected command after '|'\n");
                syntax_error = 1;
                break;
            }
            if ((t->type == TOK_AND || t->type == TOK_OR) && i + 1 >= ntoks) {
                fprintf(stderr, "os-shell: syntax error: dangling '%s'\n",
                        t->type == TOK_AND ? "&&" : "||");
                syntax_error = 1;
                break;
            }
            finish_pipeline(&cmds, &cur, &pipelines,
                            t->type == TOK_AND ? 1 : (t->type == TOK_OR ? 2 : 0),
                            0);
            break;
        }
    }

    for (int i = 0; i < ntoks; i++) {
        if (toks[i].type == TOK_WORD) free(toks[i].value);
    }
    free(toks);

    if (!syntax_error && cmds.count > 0 && cur->argc == 0) {
        fprintf(stderr, "os-shell: syntax error: expected command after '|'\n");
        syntax_error = 1;
    }

    if (!syntax_error && cur->argc == 0 && (cur->infile || cur->outfile)) {
        fprintf(stderr, "os-shell: syntax error: redirection without command\n");
        syntax_error = 1;
    }

    if (syntax_error) {
        free_command(cur);
        for (size_t i = 0; i < cmds.count; i++) free_command(cmds.items[i]);
        free(cmds.items);
        for (size_t i = 0; i < pipelines.count; i++) free_pipeline(pipelines.items[i]);
        free(pipelines.items);
        *out_count = 0;
        return NULL;
    }

    if (cur->argc > 0 || cmds.count > 0) {
        finish_pipeline(&cmds, &cur, &pipelines, 0, 0);
    }
    free_command(cur);

    if (pipelines.count == 0) {
        free(pipelines.items);
        *out_count = 0;
        return NULL;
    }

    *out_count = (int)pipelines.count;
    return pipelines.items;
}

static char *expand_word_str(const char *word, int last_status) {
    size_t cap = strlen(word) + 32;
    size_t len = 0;
    char *out = malloc(cap);
    if (!out) {
        perror("malloc");
        exit(EXIT_FAILURE);
    }

    for (const char *p = word; *p; ) {
        if (*p == OS_SHELL_ESCAPED_DOLLAR) {
            out = buf_push(out, &len, &cap, '$');
            p++;
            continue;
        }
        if (*p == '$' && p[1] != '\0') {
            if (p[1] == '?') {
                char num[16];
                snprintf(num, sizeof(num), "%d", last_status);
                for (size_t k = 0; num[k]; k++) {
                    out = buf_push(out, &len, &cap, num[k]);
                }
                p += 2;
                continue;
            }
            if (isalpha((unsigned char)p[1]) || p[1] == '_') {
                const char *start = p + 1;
                const char *end = start;
                while (isalnum((unsigned char)*end) || *end == '_') end++;
                size_t nlen = (size_t)(end - start);
                char *name = malloc(nlen + 1);
                if (name) {
                    memcpy(name, start, nlen);
                    name[nlen] = '\0';
                    const char *val = getenv(name);
                    free(name);
                    if (val) {
                        for (size_t k = 0; val[k]; k++) {
                            out = buf_push(out, &len, &cap, val[k]);
                        }
                    }
                }
                p = end;
                continue;
            }
        }
        out = buf_push(out, &len, &cap, *p++);
    }

    out[len] = '\0';
    return out;
}

void expand_pipeline(Pipeline *p, int last_status) {
    for (int i = 0; i < p->count; i++) {
        Command *c = p->cmds[i];
        for (int j = 0; j < c->argc; j++) {
            char *expanded = expand_word_str(c->argv[j], last_status);
            free(c->argv[j]);
            c->argv[j] = expanded;
        }
        if (c->infile) {
            char *e = expand_word_str(c->infile, last_status);
            free(c->infile);
            c->infile = e;
        }
        if (c->outfile) {
            char *e = expand_word_str(c->outfile, last_status);
            free(c->outfile);
            c->outfile = e;
        }
    }
}
