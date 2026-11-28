#include "shell.h"

static int apply_redirections(const Command *cmd) {
    if (cmd->infile) {
        int fd = open(cmd->infile, O_RDONLY);
        if (fd == -1) {
            perror(cmd->infile);
            return -1;
        }
        if (dup2(fd, STDIN_FILENO) == -1) {
            perror("dup2");
            close(fd);
            return -1;
        }
        close(fd);
    }

    if (cmd->outfile) {
        int flags = O_WRONLY | O_CREAT | (cmd->append ? O_APPEND : O_TRUNC);
        int fd = open(cmd->outfile, flags, 0644);
        if (fd == -1) {
            perror(cmd->outfile);
            return -1;
        }
        if (dup2(fd, STDOUT_FILENO) == -1) {
            perror("dup2");
            close(fd);
            return -1;
        }
        close(fd);
    }

    return 0;
}

static void child_exit(int code) {
    fflush(stdout);
    fflush(stderr);
    _exit(code);
}

int exec_command_in_child(Command *cmd) {
    if (!cmd || cmd->argc == 0 || !cmd->argv[0] || cmd->argv[0][0] == '\0') {
        child_exit(0);
    }

    const char *name = cmd->argv[0];
    const BuiltinEntry *b = builtin_find(name);
    if (b) {
        int rc = b->fn(cmd->argv);
        child_exit(rc);
    }

    execvp(name, cmd->argv);
    if (errno == ENOENT) {
        fprintf(stderr, "os-shell: %s: command not found\n", name);
    } else {
        perror(name);
    }
    child_exit(127);
    return 127;
}

int execute_pipeline_chain(Pipeline *p) {
    int n = p->count;
    if (n <= 0) return 0;

    pid_t *pids = malloc(sizeof(pid_t) * (size_t)n);
    if (!pids) {
        perror("malloc");
        return 1;
    }

    fflush(stdout);
    fflush(stderr);

    ProfSample prof;
    if (!p->background) {
        profiler_begin(&prof);
    }

    /* Block SIGCHLD while forking/waiting foreground children so wait4 gets rusage */
    sigset_t oldmask;
    if (!p->background) {
        block_sigchld(&oldmask);
    }

    int prev_read = -1;
    pid_t pgid = 0;

    for (int i = 0; i < n; i++) {
        int cur_pipe[2] = { -1, -1 };
        if (i < n - 1) {
            if (pipe(cur_pipe) == -1) {
                perror("pipe");
                if (prev_read != -1) close(prev_read);
                for (int j = 0; j < i; j++) {
                    if (pids[j] > 0) kill(pids[j], SIGTERM);
                }
                if (!p->background) restore_sigmask(&oldmask);
                free(pids);
                return 1;
            }
        }

        pid_t pid = fork();
        if (pid == -1) {
            perror("fork");
            if (prev_read != -1) close(prev_read);
            if (cur_pipe[0] != -1) close(cur_pipe[0]);
            if (cur_pipe[1] != -1) close(cur_pipe[1]);
            pids[i] = -1;
            continue;
        }

        if (pid == 0) {
            if (!p->background) {
                restore_sigmask(&oldmask);
            }
            reset_child_signals();

            if (g_interactive || p->background) {
                pid_t child_pgid = (pgid == 0) ? getpid() : pgid;
                setpgid(0, child_pgid);
            }

            if (prev_read != -1) {
                if (dup2(prev_read, STDIN_FILENO) == -1) {
                    perror("dup2");
                    child_exit(EXIT_FAILURE);
                }
                close(prev_read);
            }
            if (cur_pipe[1] != -1) {
                if (dup2(cur_pipe[1], STDOUT_FILENO) == -1) {
                    perror("dup2");
                    child_exit(EXIT_FAILURE);
                }
                close(cur_pipe[0]);
                close(cur_pipe[1]);
            }

            if (apply_redirections(p->cmds[i]) == -1) {
                child_exit(EXIT_FAILURE);
            }

            exec_command_in_child(p->cmds[i]);
        }

        if (pgid == 0) pgid = pid;
        if (g_interactive || p->background) {
            setpgid(pid, pgid);
        }
        pids[i] = pid;

        if (prev_read != -1) close(prev_read);
        if (cur_pipe[1] != -1) close(cur_pipe[1]);
        prev_read = cur_pipe[0];
    }

    if (prev_read != -1) close(prev_read);

    if (p->background) {
        pid_t lead_pid = pids[n - 1] > 0 ? pids[n - 1] : pgid;
        int jid = job_add(lead_pid, pgid, p->cmds[0]->argv[0], JOB_RUNNING);
        if (g_interactive) {
            printf("[%d] %d (%s)\n", jid, (int)lead_pid, p->cmds[0]->argv[0]);
        }
        free(pids);
        return 0;
    }

    if (g_interactive && pgid > 0) {
        tcsetpgrp(STDIN_FILENO, pgid);
    }

    int last_status = 0;
    int any_stopped = 0;

    for (int i = 0; i < n; i++) {
        if (pids[i] <= 0) continue;

        int status = 0;
        struct rusage ru;
        memset(&ru, 0, sizeof(ru));

        if (profiler_wait_pid(pids[i], WUNTRACED, &status, &ru) == -1) {
            perror("wait4");
            continue;
        }
        profiler_accum_rusage(&prof, &ru);

        if (WIFSTOPPED(status)) {
            any_stopped = 1;
            if (i == n - 1) {
                last_status = 128 + WSTOPSIG(status);
            }
        } else if (i == n - 1) {
            if (WIFEXITED(status)) {
                last_status = WEXITSTATUS(status);
            } else if (WIFSIGNALED(status)) {
                int sig = WTERMSIG(status);
                if (sig != SIGPIPE) {
                    fprintf(stderr, "\nos-shell: terminated by signal %d (%s)\n",
                            sig, strsignal(sig));
                }
                last_status = 128 + sig;
            }
        }
    }

    if (g_interactive) {
        tcsetpgrp(STDIN_FILENO, g_shell_pgid);
    }

    if (any_stopped && pgid > 0) {
        int jid = job_add(pids[n - 1], pgid, p->cmds[0]->argv[0], JOB_STOPPED);
        printf("\n[%d]+ Stopped                 %s\n", jid, p->cmds[0]->argv[0]);
    }

    restore_sigmask(&oldmask);

    profiler_end(&prof, last_status, any_stopped);
    if (g_profiler_enabled) {
        profiler_print(&prof);
    }

    free(pids);
    return last_status;
}

static int is_parent_only_builtin(const char *name) {
    return strcmp(name, "cd") == 0 ||
           strcmp(name, "exit") == 0 ||
           strcmp(name, "quit") == 0 ||
           strcmp(name, "fg") == 0 ||
           strcmp(name, "bg") == 0 ||
           strcmp(name, "jobs") == 0 ||
           strcmp(name, "history") == 0 ||
           strcmp(name, "profile") == 0 ||
           strcmp(name, "limit") == 0 ||
           strcmp(name, "ptree") == 0 ||
           strcmp(name, "mkdir") == 0 ||
           strcmp(name, "help") == 0 ||
           strcmp(name, "setenv") == 0 ||
           strcmp(name, "unsetenv") == 0;
}

int run_pipeline(Pipeline *p) {
    if (!p || p->count <= 0) return 0;

    if (p->count == 1 && !p->background) {
        Command *cmd = p->cmds[0];
        if (cmd->argc > 0) {
            const char *name = cmd->argv[0];
            int has_redir = (cmd->infile != NULL || cmd->outfile != NULL);
            if (!has_redir && is_parent_only_builtin(name)) {
                const BuiltinEntry *b = builtin_find(name);
                if (b) {
                    return b->fn(cmd->argv);
                }
                if (strcmp(name, "quit") == 0) {
                    return builtin_exit(cmd->argv);
                }
            }
        }
    }

    return execute_pipeline_chain(p);
}
