#ifndef SHELL_H
#define SHELL_H

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pwd.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define OS_SHELL_MAX_INPUT    8192
#define OS_SHELL_MAX_ARGS     512
#define OS_SHELL_HISTORY_SIZE 128
#define OS_SHELL_MAX_JOBS     128
#define OS_SHELL_MAX_CMD_LEN  512
#define OS_SHELL_ESCAPED_DOLLAR '\x01'

typedef struct {
    char **argv;
    int    argc;
    char  *infile;
    char  *outfile;
    int    append;
} Command;

typedef struct {
    Command **cmds;
    int       count;
    int       connector;   /* 0 = none/';', 1 = '&&', 2 = '||' */
    int       background;  /* 1 if terminated by '&' */
} Pipeline;

typedef struct {
    char *commands[OS_SHELL_HISTORY_SIZE];
    int   count;
    int   current;
} History;

typedef enum {
    JOB_RUNNING = 0,
    JOB_STOPPED = 1
} JobState;

typedef struct {
    int      id;
    pid_t    pgid;
    pid_t    pid;
    char     command[OS_SHELL_MAX_CMD_LEN];
    JobState state;
    int      active;
} Job;

typedef struct {
    const char *name;
    int (*fn)(char **args);
    const char *help_text;
} BuiltinEntry;

typedef struct {
    struct timespec t_start;
    struct timespec t_end;
    struct rusage   ru_sum;
    int             exit_code;
    int             stopped;
} ProfSample;

/* Global shell state */
extern pid_t   g_shell_pid;
extern pid_t   g_shell_pgid;
extern int     g_interactive;
extern int     g_profiler_enabled;
extern int     g_last_status;
extern int     g_should_exit;
extern int     g_exit_code;
extern History g_history;
extern char   *g_initial_dir;

/* parser.c */
Pipeline **parse_input(const char *input, int *out_count);
void       free_command(Command *cmd);
void       free_pipeline(Pipeline *p);
void       free_pipelines(Pipeline **pipelines, int count);
void       expand_pipeline(Pipeline *p, int last_status);

/* executor.c */
int run_pipeline(Pipeline *p);
int execute_pipeline_chain(Pipeline *p);
int run_command_line(const char *line);
int exec_command_in_child(Command *cmd);

/* builtins.c */
const BuiltinEntry *builtins_table(void);
const BuiltinEntry *builtin_find(const char *name);
int builtin_cd(char **args);
int builtin_pwd(char **args);
int builtin_echo(char **args);
int builtin_mkdir(char **args);
int builtin_history(char **args);
int builtin_jobs(char **args);
int builtin_fg(char **args);
int builtin_bg(char **args);
int builtin_ptree(char **args);
int builtin_limit(char **args);
int builtin_profile(char **args);
int builtin_setenv(char **args);
int builtin_unsetenv(char **args);
int builtin_env(char **args);
int builtin_which(char **args);
int builtin_help(char **args);
int builtin_exit(char **args);

/* jobs.c */
void setup_parent_signals(void);
void reset_child_signals(void);
void block_sigchld(sigset_t *oldset);
void restore_sigmask(const sigset_t *oldset);
int  job_add(pid_t pid, pid_t pgid, const char *cmd, JobState state);
void job_remove_by_pid(pid_t pid);
Job *job_find(const char *spec);
void job_list(void);
int  job_foreground(Job *job);
int  job_background(Job *job);
void reap_background_jobs(int announce);

/* profiler.c */
void profiler_begin(ProfSample *s);
void profiler_accum_rusage(ProfSample *s, const struct rusage *ru);
void profiler_end(ProfSample *s, int exit_code, int stopped);
void profiler_print(const ProfSample *s);
int  profiler_wait_pid(pid_t pid, int options, int *status_out, struct rusage *ru_out);

/* proc_tree.c */
int proc_tree_print(pid_t root_pid);

/* terminal.c */
void  history_init(History *hist);
void  history_add(History *hist, const char *cmd);
void  history_free(History *hist);
void  history_print(const History *hist);
char *read_input_tty(History *hist, const char *prompt, size_t prompt_vis_len);
char *read_input_plain(void);

/* main.c */
void format_prompt(char *buf, size_t sz, size_t *vis_len);

#endif /* SHELL_H */
