#include "shell.h"

void profiler_begin(ProfSample *s) {
    memset(s, 0, sizeof(*s));
    clock_gettime(CLOCK_MONOTONIC, &s->t_start);
}

void profiler_accum_rusage(ProfSample *s, const struct rusage *ru) {
    if (!ru) return;

    s->ru_sum.ru_utime.tv_sec  += ru->ru_utime.tv_sec;
    s->ru_sum.ru_utime.tv_usec += ru->ru_utime.tv_usec;
    if (s->ru_sum.ru_utime.tv_usec >= 1000000L) {
        s->ru_sum.ru_utime.tv_sec  += s->ru_sum.ru_utime.tv_usec / 1000000L;
        s->ru_sum.ru_utime.tv_usec %= 1000000L;
    }

    s->ru_sum.ru_stime.tv_sec  += ru->ru_stime.tv_sec;
    s->ru_sum.ru_stime.tv_usec += ru->ru_stime.tv_usec;
    if (s->ru_sum.ru_stime.tv_usec >= 1000000L) {
        s->ru_sum.ru_stime.tv_sec  += s->ru_sum.ru_stime.tv_usec / 1000000L;
        s->ru_sum.ru_stime.tv_usec %= 1000000L;
    }

    s->ru_sum.ru_nvcsw  += ru->ru_nvcsw;
    s->ru_sum.ru_nivcsw += ru->ru_nivcsw;
    s->ru_sum.ru_minflt += ru->ru_minflt;
    s->ru_sum.ru_majflt += ru->ru_majflt;
}

void profiler_end(ProfSample *s, int exit_code, int stopped) {
    clock_gettime(CLOCK_MONOTONIC, &s->t_end);
    s->exit_code = exit_code;
    s->stopped   = stopped;
}

void profiler_print(const ProfSample *s) {
    double wall_ms = (double)(s->t_end.tv_sec - s->t_start.tv_sec) * 1000.0 +
                     (double)(s->t_end.tv_nsec - s->t_start.tv_nsec) / 1e6;
    if (wall_ms < 0.0) wall_ms = 0.0;

    double user_ms = (double)s->ru_sum.ru_utime.tv_sec * 1000.0 +
                     (double)s->ru_sum.ru_utime.tv_usec / 1000.0;
    double sys_ms  = (double)s->ru_sum.ru_stime.tv_sec * 1000.0 +
                     (double)s->ru_sum.ru_stime.tv_usec / 1000.0;

    long ctx = s->ru_sum.ru_nvcsw + s->ru_sum.ru_nivcsw;
    long pf  = s->ru_sum.ru_minflt + s->ru_sum.ru_majflt;

    if (isatty(STDERR_FILENO)) {
        fprintf(stderr,
                "\033[2m[exit: %d | wall: %.1fms | user: %.1fms | sys: %.1fms | ctx: %ld | pf: %ld]\033[0m\n",
                s->exit_code, wall_ms, user_ms, sys_ms, ctx, pf);
    } else {
        fprintf(stderr,
                "[exit: %d | wall: %.1fms | user: %.1fms | sys: %.1fms | ctx: %ld | pf: %ld]\n",
                s->exit_code, wall_ms, user_ms, sys_ms, ctx, pf);
    }
}

int profiler_wait_pid(pid_t pid, int options, int *status_out, struct rusage *ru_out) {
    pid_t r;
    do {
        r = wait4(pid, status_out, options, ru_out);
    } while (r == -1 && errno == EINTR);
    return (int)r;
}
