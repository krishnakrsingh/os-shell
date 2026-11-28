#include "shell.h"

pid_t   g_shell_pid        = 0;
pid_t   g_shell_pgid       = 0;
int     g_interactive      = 0;
int     g_profiler_enabled = 0;
int     g_last_status      = 0;
int     g_should_exit      = 0;
int     g_exit_code        = 0;
History g_history;
char   *g_initial_dir      = NULL;

void format_prompt(char *buf, size_t sz, size_t *vis_len) {
    const char *user = getenv("USER");
    if (!user || !user[0]) {
        struct passwd *pw = getpwuid(getuid());
        user = (pw && pw->pw_name) ? pw->pw_name : "user";
    }

    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd))) {
        snprintf(cwd, sizeof(cwd), "?");
    }

    const char *home = getenv("HOME");
    char disp_cwd[PATH_MAX];
    if (home && home[0]) {
        size_t hlen = strlen(home);
        if (strncmp(cwd, home, hlen) == 0 && (cwd[hlen] == '\0' || cwd[hlen] == '/')) {
            snprintf(disp_cwd, sizeof(disp_cwd), "~%s", cwd + hlen);
        } else {
            snprintf(disp_cwd, sizeof(disp_cwd), "%s", cwd);
        }
    } else {
        snprintf(disp_cwd, sizeof(disp_cwd), "%s", cwd);
    }

    snprintf(buf, sz, "\033[1;32m%s@os-shell\033[0m:\033[1;34m%s\033[0m$ ", user, disp_cwd);
    if (vis_len) {
        *vis_len = strlen(user) + strlen("@os-shell:") + strlen(disp_cwd) + strlen("$ ");
    }
}

int run_command_line(const char *line) {
    if (!line || line[0] == '\0') {
        return g_last_status;
    }

    int pipeline_count = 0;
    Pipeline **pipelines = parse_input(line, &pipeline_count);
    if (!pipelines) {
        g_last_status = 2;
        return g_last_status;
    }

    int skip = 0;
    for (int i = 0; i < pipeline_count && !g_should_exit; i++) {
        reap_background_jobs(g_interactive);
        Pipeline *p = pipelines[i];

        if (!skip) {
            expand_pipeline(p, g_last_status);
            g_last_status = run_pipeline(p);
        }

        if (p->connector == 1) {
            skip = (g_last_status != 0);
        } else if (p->connector == 2) {
            skip = (g_last_status == 0);
        } else {
            skip = 0;
        }
    }

    free_pipelines(pipelines, pipeline_count);
    reap_background_jobs(g_interactive);
    return g_last_status;
}

static void shell_repl(void) {
    char prompt[PATH_MAX + 128];
    size_t prompt_vis = 0;

    while (!g_should_exit) {
        reap_background_jobs(g_interactive);

        char *input = NULL;
        if (g_interactive) {
            format_prompt(prompt, sizeof(prompt), &prompt_vis);
            printf("%s", prompt);
            fflush(stdout);
            input = read_input_tty(&g_history, prompt, prompt_vis);
        } else {
            input = read_input_plain();
        }

        if (!input) {
            if (g_interactive) {
                printf("\n");
            }
            break;
        }

        if (input[0] == '\0') {
            free(input);
            continue;
        }

        history_add(&g_history, input);
        run_command_line(input);
        free(input);
    }
}

int main(int argc, char **argv) {
    setvbuf(stdout, NULL, _IOLBF, 0);

    g_shell_pid   = getpid();
    g_shell_pgid  = g_shell_pid;
    g_initial_dir = getcwd(NULL, 0);
    history_init(&g_history);

    /* Non-interactive -c "<cmd>" mode */
    if (argc >= 2 && strcmp(argv[1], "-c") == 0) {
        if (argc < 3) {
            fprintf(stderr, "os-shell: -c requires a command string\n");
            history_free(&g_history);
            free(g_initial_dir);
            return 2;
        }
        g_interactive      = 0;
        g_profiler_enabled = 0;
        setup_parent_signals();

        /* Concatenate remaining args with spaces if multiple tokens passed after -c */
        size_t total = 1;
        for (int i = 2; i < argc; i++) {
            total += strlen(argv[i]) + 1;
        }
        char *cmd = malloc(total);
        if (!cmd) {
            perror("malloc");
            history_free(&g_history);
            free(g_initial_dir);
            return 1;
        }
        cmd[0] = '\0';
        for (int i = 2; i < argc; i++) {
            if (i > 2) strcat(cmd, " ");
            strcat(cmd, argv[i]);
        }

        int status = run_command_line(cmd);
        free(cmd);
        history_free(&g_history);
        free(g_initial_dir);
        return g_should_exit ? g_exit_code : status;
    }

    g_interactive      = isatty(STDIN_FILENO);
    g_profiler_enabled = g_interactive ? 1 : 0;

    if (g_interactive) {
        while (tcgetpgrp(STDIN_FILENO) != (g_shell_pgid = getpgrp())) {
            kill(-g_shell_pgid, SIGTTIN);
        }
        setpgid(g_shell_pid, g_shell_pid);
        g_shell_pgid = g_shell_pid;
        tcsetpgrp(STDIN_FILENO, g_shell_pgid);
    }

    setup_parent_signals();
    shell_repl();

    history_free(&g_history);
    free(g_initial_dir);
    return g_should_exit ? g_exit_code : g_last_status;
}
