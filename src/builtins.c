#include "shell.h"

static int mkdir_p(const char *path, mode_t mode) {
    char tmp[PATH_MAX];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(tmp, path, len + 1);
    if (tmp[len - 1] == '/' && len > 1) {
        tmp[len - 1] = '\0';
    }
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
            *p = '/';
        }
    }
    if (mkdir(tmp, mode) != 0 && errno != EEXIST) return -1;
    return 0;
}

int builtin_cd(char **args) {
    const char *target = args[1];
    if (!target || target[0] == '\0') {
        target = getenv("HOME");
        if (!target) target = g_initial_dir ? g_initial_dir : "/";
    } else if (strcmp(target, "-") == 0) {
        target = getenv("OLDPWD");
        if (!target) {
            fprintf(stderr, "os-shell: cd: OLDPWD not set\n");
            return 1;
        }
        printf("%s\n", target);
    }

    char oldpwd[PATH_MAX];
    if (!getcwd(oldpwd, sizeof(oldpwd))) {
        oldpwd[0] = '\0';
    }

    if (chdir(target) != 0) {
        perror("os-shell: cd");
        return 1;
    }

    if (oldpwd[0] != '\0') setenv("OLDPWD", oldpwd, 1);
    char newpwd[PATH_MAX];
    if (getcwd(newpwd, sizeof(newpwd))) {
        setenv("PWD", newpwd, 1);
    }
    return 0;
}

int builtin_pwd(char **args) {
    (void)args;
    char *cwd = getcwd(NULL, 0);
    if (!cwd) {
        perror("os-shell: pwd");
        return 1;
    }
    printf("%s\n", cwd);
    free(cwd);
    return 0;
}

int builtin_echo(char **args) {
    int newline = 1;
    int i = 1;

    if (args[1] && strcmp(args[1], "-n") == 0) {
        newline = 0;
        i++;
    }

    for (; args[i]; i++) {
        printf("%s", args[i]);
        if (args[i + 1]) printf(" ");
    }
    if (newline) printf("\n");
    return 0;
}

int builtin_mkdir(char **args) {
    if (!args[1]) {
        fprintf(stderr, "os-shell: mkdir: missing operand\n");
        return 1;
    }

    int parents = 0;
    int i = 1;
    if (strcmp(args[1], "-p") == 0) {
        parents = 1;
        i++;
    }
    if (!args[i]) {
        fprintf(stderr, "os-shell: mkdir: missing operand\n");
        return 1;
    }

    int rc = 0;
    for (; args[i]; i++) {
        int res = parents ? mkdir_p(args[i], 0755) : mkdir(args[i], 0755);
        if (res != 0) {
            perror(args[i]);
            rc = 1;
        }
    }
    return rc;
}

int builtin_history(char **args) {
    (void)args;
    history_print(&g_history);
    return 0;
}

int builtin_jobs(char **args) {
    (void)args;
    reap_background_jobs(0);
    job_list();
    return 0;
}

int builtin_fg(char **args) {
    Job *job = job_find(args[1]);
    if (!job) {
        fprintf(stderr, "os-shell: fg: no such job\n");
        return 1;
    }
    return job_foreground(job);
}

int builtin_bg(char **args) {
    Job *job = job_find(args[1]);
    if (!job) {
        fprintf(stderr, "os-shell: bg: no such job\n");
        return 1;
    }
    return job_background(job);
}

int builtin_ptree(char **args) {
    reap_background_jobs(0);
    pid_t root = g_shell_pid;
    if (args[1]) {
        char *end = NULL;
        long val = strtol(args[1], &end, 10);
        if (!end || *end != '\0' || val <= 0) {
            fprintf(stderr, "os-shell: ptree: invalid pid '%s'\n", args[1]);
            return 1;
        }
        root = (pid_t)val;
    }
    return proc_tree_print(root);
}

static int parse_positive_long(const char *s, long *out) {
    if (!s || !s[0]) return -1;
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || !end || *end != '\0' || v <= 0) return -1;
    *out = v;
    return 0;
}

int builtin_limit(char **args) {
    long cpu_sec = -1;
    long mem_mb  = -1;
    int idx = 1;

    while (args[idx] && strncmp(args[idx], "--", 2) == 0) {
        if (strcmp(args[idx], "--cpu") == 0) {
            if (!args[idx + 1] || parse_positive_long(args[idx + 1], &cpu_sec) != 0) {
                fprintf(stderr, "os-shell: limit: --cpu requires a positive integer (seconds)\n");
                return 1;
            }
            idx += 2;
        } else if (strcmp(args[idx], "--mem") == 0) {
            if (!args[idx + 1] || parse_positive_long(args[idx + 1], &mem_mb) != 0) {
                fprintf(stderr, "os-shell: limit: --mem requires a positive integer (MB)\n");
                return 1;
            }
            idx += 2;
        } else {
            fprintf(stderr, "os-shell: limit: unknown option '%s'\n", args[idx]);
            fprintf(stderr, "Usage: limit [--cpu <sec>] [--mem <MB>] <command...>\n");
            return 1;
        }
    }

    if ((cpu_sec < 0 && mem_mb < 0) || !args[idx]) {
        fprintf(stderr, "Usage: limit [--cpu <sec>] [--mem <MB>] <command...>\n");
        return 1;
    }

    fflush(stdout);
    fflush(stderr);

    ProfSample prof;
    profiler_begin(&prof);

    sigset_t oldmask;
    block_sigchld(&oldmask);

    pid_t pid = fork();
    if (pid == -1) {
        perror("os-shell: limit: fork");
        restore_sigmask(&oldmask);
        return 1;
    }

    if (pid == 0) {
        restore_sigmask(&oldmask);
        reset_child_signals();

        if (cpu_sec > 0) {
            struct rlimit rl = { (rlim_t)cpu_sec, (rlim_t)(cpu_sec + 1) };
            if (setrlimit(RLIMIT_CPU, &rl) != 0) {
                perror("setrlimit(RLIMIT_CPU)");
                _exit(126);
            }
        }
        if (mem_mb > 0) {
            rlim_t bytes = (rlim_t)mem_mb * 1024ULL * 1024ULL;
            struct rlimit rl = { bytes, bytes };
            if (setrlimit(RLIMIT_AS, &rl) != 0) {
                perror("setrlimit(RLIMIT_AS)");
                _exit(126);
            }
        }

        execvp(args[idx], &args[idx]);
        if (errno == ENOENT) {
            fprintf(stderr, "os-shell: %s: command not found\n", args[idx]);
        } else {
            perror(args[idx]);
        }
        _exit(127);
    }

    int status = 0;
    struct rusage ru;
    memset(&ru, 0, sizeof(ru));

    if (profiler_wait_pid(pid, 0, &status, &ru) == -1) {
        perror("wait4");
        restore_sigmask(&oldmask);
        return 1;
    }
    restore_sigmask(&oldmask);

    profiler_accum_rusage(&prof, &ru);

    int exit_code = 0;
    if (WIFEXITED(status)) {
        exit_code = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        int sig = WTERMSIG(status);
        fprintf(stderr, "os-shell: limit: child killed by signal %d (%s)\n",
                sig, strsignal(sig));
        exit_code = 128 + sig;
    }

    profiler_end(&prof, exit_code, 0);
    if (g_profiler_enabled) {
        profiler_print(&prof);
    }
    return exit_code;
}

int builtin_profile(char **args) {
    if (!args[1]) {
        printf("profiler: %s\n", g_profiler_enabled ? "on" : "off");
        return 0;
    }
    if (strcmp(args[1], "on") == 0) {
        g_profiler_enabled = 1;
        printf("profiler: on\n");
        return 0;
    }
    if (strcmp(args[1], "off") == 0) {
        g_profiler_enabled = 0;
        printf("profiler: off\n");
        return 0;
    }
    fprintf(stderr, "Usage: profile [on|off]\n");
    return 1;
}

int builtin_setenv(char **args) {
    if (!args[1]) {
        fprintf(stderr, "Usage: setenv VAR=VALUE | setenv VAR VALUE\n");
        return 1;
    }
    if (args[2]) {
        if (setenv(args[1], args[2], 1) != 0) {
            perror("setenv");
            return 1;
        }
        return 0;
    }
    char *eq = strchr(args[1], '=');
    if (!eq || eq == args[1]) {
        fprintf(stderr, "Usage: setenv VAR=VALUE | setenv VAR VALUE\n");
        return 1;
    }
    size_t klen = (size_t)(eq - args[1]);
    char *key = malloc(klen + 1);
    if (!key) return 1;
    memcpy(key, args[1], klen);
    key[klen] = '\0';
    int rc = setenv(key, eq + 1, 1);
    free(key);
    if (rc != 0) {
        perror("setenv");
        return 1;
    }
    return 0;
}

int builtin_unsetenv(char **args) {
    if (!args[1]) {
        fprintf(stderr, "Usage: unsetenv VAR\n");
        return 1;
    }
    if (unsetenv(args[1]) != 0) {
        perror("unsetenv");
        return 1;
    }
    return 0;
}

int builtin_env(char **args) {
    (void)args;
    extern char **environ;
    for (char **e = environ; e && *e; e++) {
        printf("%s\n", *e);
    }
    return 0;
}

int builtin_which(char **args) {
    if (!args[1]) {
        fprintf(stderr, "os-shell: which: missing argument\n");
        return 1;
    }
    if (builtin_find(args[1])) {
        printf("%s: shell built-in command\n", args[1]);
        return 0;
    }
    const char *path_env = getenv("PATH");
    if (!path_env) return 1;

    char *copy = strdup(path_env);
    if (!copy) return 1;

    int found = 0;
    char *save = NULL;
    for (char *dir = strtok_r(copy, ":", &save); dir; dir = strtok_r(NULL, ":", &save)) {
        size_t len = strlen(dir) + strlen(args[1]) + 2;
        char *full = malloc(len);
        if (!full) continue;
        snprintf(full, len, "%s/%s", dir, args[1]);
        if (access(full, X_OK) == 0) {
            printf("%s\n", full);
            free(full);
            found = 1;
            break;
        }
        free(full);
    }
    free(copy);
    if (!found) {
        fprintf(stderr, "%s: not found\n", args[1]);
        return 1;
    }
    return 0;
}

int builtin_help(char **args) {
    (void)args;
    printf("os-shell built-in commands:\n");
    const BuiltinEntry *tbl = builtins_table();
    for (size_t i = 0; tbl[i].name != NULL; i++) {
        printf("  %s\n", tbl[i].help_text);
    }
    return 0;
}

int builtin_exit(char **args) {
    int code = g_last_status;
    if (args[1]) {
        char *end = NULL;
        long v = strtol(args[1], &end, 10);
        if (end && *end == '\0') {
            code = (int)(v & 0xff);
        } else {
            fprintf(stderr, "os-shell: exit: %s: numeric argument required\n", args[1]);
            code = 2;
        }
    }
    g_should_exit = 1;
    g_exit_code   = code;
    return code;
}

static const BuiltinEntry g_builtins[] = {
    { "cd",       builtin_cd,       "cd [dir]                       Change working directory" },
    { "pwd",      builtin_pwd,      "pwd                            Print working directory" },
    { "echo",     builtin_echo,     "echo [-n] [args...]            Print arguments" },
    { "mkdir",    builtin_mkdir,    "mkdir [-p] <dir...>            Create directories" },
    { "history",  builtin_history,  "history                        Display command history" },
    { "jobs",     builtin_jobs,     "jobs                           List background/stopped jobs" },
    { "fg",       builtin_fg,       "fg [%id]                       Resume job in foreground" },
    { "bg",       builtin_bg,       "bg [%id]                       Resume stopped job in background" },
    { "ptree",    builtin_ptree,    "ptree [pid]                    Render /proc process tree" },
    { "limit",    builtin_limit,    "limit [--cpu s] [--mem MB] cmd Run inside rlimit sandbox" },
    { "profile",  builtin_profile,  "profile [on|off]               Toggle kernel resource profiler" },
    { "setenv",   builtin_setenv,   "setenv VAR=VAL | VAR VAL       Set environment variable" },
    { "unsetenv", builtin_unsetenv, "unsetenv VAR                   Unset environment variable" },
    { "env",      builtin_env,      "env                            Print environment" },
    { "which",    builtin_which,    "which <cmd>                    Locate command in PATH" },
    { "help",     builtin_help,     "help                           Display built-in commands" },
    { "exit",     builtin_exit,     "exit [code]                    Exit os-shell" },
    { NULL, NULL, NULL }
};

const BuiltinEntry *builtins_table(void) {
    return g_builtins;
}

const BuiltinEntry *builtin_find(const char *name) {
    if (!name) return NULL;
    for (size_t i = 0; g_builtins[i].name != NULL; i++) {
        if (strcmp(g_builtins[i].name, name) == 0) {
            return &g_builtins[i];
        }
    }
    return NULL;
}
