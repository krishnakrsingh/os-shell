#include "shell.h"

static Job g_jobs[OS_SHELL_MAX_JOBS];
static int g_next_job_id = 1;

typedef struct {
    pid_t pid;
    int   status;
} ReapedEntry;

#define REAP_RING_CAP 256
static volatile sig_atomic_t g_reap_head = 0;
static volatile sig_atomic_t g_reap_tail = 0;
static ReapedEntry           g_reap_ring[REAP_RING_CAP];

static void sigchld_handler(int sig) {
    (void)sig;
    int saved_errno = errno;
    int status = 0;
    pid_t pid;

    /* Immediately reap all exited children so 0 zombie (Z) processes ever exist */
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        sig_atomic_t next = (g_reap_head + 1) % REAP_RING_CAP;
        if (next != g_reap_tail) {
            g_reap_ring[g_reap_head].pid    = pid;
            g_reap_ring[g_reap_head].status = status;
            g_reap_head = next;
        }
    }

    errno = saved_errno;
}

void setup_parent_signals(void) {
    struct sigaction sa_ign;
    memset(&sa_ign, 0, sizeof(sa_ign));
    sa_ign.sa_handler = SIG_IGN;
    sigemptyset(&sa_ign.sa_mask);

    sigaction(SIGINT, &sa_ign, NULL);
    sigaction(SIGTSTP, &sa_ign, NULL);
    sigaction(SIGQUIT, &sa_ign, NULL);
    sigaction(SIGTTOU, &sa_ign, NULL);
    sigaction(SIGTTIN, &sa_ign, NULL);

    struct sigaction sa_chld;
    memset(&sa_chld, 0, sizeof(sa_chld));
    sa_chld.sa_handler = sigchld_handler;
    sigemptyset(&sa_chld.sa_mask);
    sa_chld.sa_flags = SA_RESTART;
    sigaction(SIGCHLD, &sa_chld, NULL);
}

void reset_child_signals(void) {
    struct sigaction sa_dfl;
    memset(&sa_dfl, 0, sizeof(sa_dfl));
    sa_dfl.sa_handler = SIG_DFL;
    sigemptyset(&sa_dfl.sa_mask);

    sigaction(SIGINT, &sa_dfl, NULL);
    sigaction(SIGTSTP, &sa_dfl, NULL);
    sigaction(SIGQUIT, &sa_dfl, NULL);
    sigaction(SIGTTOU, &sa_dfl, NULL);
    sigaction(SIGTTIN, &sa_dfl, NULL);
    sigaction(SIGCHLD, &sa_dfl, NULL);
}

void block_sigchld(sigset_t *oldset) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD);
    sigprocmask(SIG_BLOCK, &set, oldset);
}

void restore_sigmask(const sigset_t *oldset) {
    sigprocmask(SIG_SETMASK, oldset, NULL);
}

int job_add(pid_t pid, pid_t pgid, const char *cmd, JobState state) {
    for (int i = 0; i < OS_SHELL_MAX_JOBS; i++) {
        if (!g_jobs[i].active) {
            g_jobs[i].active = 1;
            g_jobs[i].id     = g_next_job_id++;
            g_jobs[i].pid    = pid;
            g_jobs[i].pgid   = pgid;
            g_jobs[i].state  = state;
            snprintf(g_jobs[i].command, OS_SHELL_MAX_CMD_LEN, "%s", cmd ? cmd : "");
            return g_jobs[i].id;
        }
    }
    fprintf(stderr, "os-shell: job table full, not tracking pid %d\n", (int)pid);
    return -1;
}

void job_remove_by_pid(pid_t pid) {
    for (int i = 0; i < OS_SHELL_MAX_JOBS; i++) {
        if (g_jobs[i].active && g_jobs[i].pid == pid) {
            g_jobs[i].active = 0;
            return;
        }
    }
}

Job *job_find(const char *spec) {
    if (!spec) {
        Job *latest = NULL;
        for (int i = 0; i < OS_SHELL_MAX_JOBS; i++) {
            if (g_jobs[i].active && (!latest || g_jobs[i].id > latest->id)) {
                latest = &g_jobs[i];
            }
        }
        return latest;
    }

    if (spec[0] == '%') spec++;
    char *end = NULL;
    long id = strtol(spec, &end, 10);
    if (!end || *end != '\0' || id <= 0) return NULL;

    for (int i = 0; i < OS_SHELL_MAX_JOBS; i++) {
        if (g_jobs[i].active && g_jobs[i].id == (int)id) {
            return &g_jobs[i];
        }
    }
    return NULL;
}

void job_list(void) {
    for (int i = 0; i < OS_SHELL_MAX_JOBS; i++) {
        if (g_jobs[i].active) {
            printf("[%d] %-8s %d  %s\n",
                   g_jobs[i].id,
                   g_jobs[i].state == JOB_STOPPED ? "Stopped" : "Running",
                   (int)g_jobs[i].pid,
                   g_jobs[i].command);
        }
    }
}

int job_foreground(Job *job) {
    if (!job || !job->active) return 1;

    pid_t pgid = job->pgid > 0 ? job->pgid : job->pid;
    pid_t pid  = job->pid;
    int   jid  = job->id;
    char  cmd[OS_SHELL_MAX_CMD_LEN];
    snprintf(cmd, sizeof(cmd), "%s", job->command);

    printf("%s\n", cmd);

    sigset_t oldmask;
    block_sigchld(&oldmask);

    if (g_interactive) {
        tcsetpgrp(STDIN_FILENO, pgid);
    }
    if (job->state == JOB_STOPPED) {
        kill(-pgid, SIGCONT);
        job->state = JOB_RUNNING;
    }

    int status = 0;
    struct rusage ru;
    memset(&ru, 0, sizeof(ru));
    ProfSample prof;
    profiler_begin(&prof);

    pid_t r = profiler_wait_pid(pid, WUNTRACED, &status, &ru);
    profiler_accum_rusage(&prof, &ru);

    if (g_interactive) {
        tcsetpgrp(STDIN_FILENO, g_shell_pgid);
    }

    int rc = 0;
    int stopped = 0;
    if (r > 0) {
        if (WIFSTOPPED(status)) {
            stopped = 1;
            job->state = JOB_STOPPED;
            printf("\n[%d]+ Stopped                 %s\n", jid, cmd);
            rc = 128 + WSTOPSIG(status);
        } else {
            job->active = 0;
            if (WIFEXITED(status)) rc = WEXITSTATUS(status);
            else if (WIFSIGNALED(status)) rc = 128 + WTERMSIG(status);
        }
    } else {
        job->active = 0;
    }

    restore_sigmask(&oldmask);

    profiler_end(&prof, rc, stopped);
    if (g_profiler_enabled) {
        profiler_print(&prof);
    }
    return rc;
}

int job_background(Job *job) {
    if (!job || !job->active) return 1;
    pid_t pgid = job->pgid > 0 ? job->pgid : job->pid;
    job->state = JOB_RUNNING;
    if (kill(-pgid, SIGCONT) != 0) {
        perror("os-shell: bg");
        return 1;
    }
    printf("[%d]+ %s &\n", job->id, job->command);
    return 0;
}

static void handle_reaped_pid(pid_t pid, int status, int announce) {
    (void)status;
    for (int i = 0; i < OS_SHELL_MAX_JOBS; i++) {
        if (g_jobs[i].active && g_jobs[i].pid == pid) {
            if (announce) {
                printf("[%d]+ Done                    %s (pid %d)\n",
                       g_jobs[i].id, g_jobs[i].command, (int)pid);
            }
            g_jobs[i].active = 0;
            return;
        }
    }
}

void reap_background_jobs(int announce) {
    sigset_t oldmask;
    block_sigchld(&oldmask);

    while (g_reap_tail != g_reap_head) {
        ReapedEntry e = g_reap_ring[g_reap_tail];
        g_reap_tail = (g_reap_tail + 1) % REAP_RING_CAP;
        handle_reaped_pid(e.pid, e.status, announce);
    }

    int status = 0;
    pid_t pid;
    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        handle_reaped_pid(pid, status, announce);
    }

    restore_sigmask(&oldmask);
}
