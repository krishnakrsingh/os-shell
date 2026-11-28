#include "shell.h"

typedef struct {
    pid_t pid;
    pid_t ppid;
    char  state;
    char  comm[64];
} ProcNode;

static int parse_proc_entry(pid_t pid, ProcNode *node) {
    char stat_path[64];
    snprintf(stat_path, sizeof(stat_path), "/proc/%d/stat", (int)pid);

    int fd = open(stat_path, O_RDONLY);
    if (fd == -1) return -1;

    char buf[1024];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    close(fd);
    if (n <= 0) return -1;
    buf[n] = '\0';

    char *rparen = strrchr(buf, ')');
    char *lparen = strchr(buf, '(');
    if (!lparen || !rparen || rparen < lparen) return -1;

    char state = '?';
    int  ppid  = 0;
    if (sscanf(rparen + 2, "%c %d", &state, &ppid) != 2) {
        return -1;
    }

    node->pid   = pid;
    node->ppid  = (pid_t)ppid;
    node->state = state;

    /* Prefer /proc/[pid]/comm for exact untruncated command name */
    char comm_path[64];
    snprintf(comm_path, sizeof(comm_path), "/proc/%d/comm", (int)pid);
    int cfd = open(comm_path, O_RDONLY);
    if (cfd != -1) {
        ssize_t cn = read(cfd, node->comm, sizeof(node->comm) - 1);
        close(cfd);
        if (cn > 0) {
            node->comm[cn] = '\0';
            char *nl = strchr(node->comm, '\n');
            if (nl) *nl = '\0';
        } else {
            snprintf(node->comm, sizeof(node->comm), "?");
        }
    } else {
        size_t clen = (size_t)(rparen - lparen - 1);
        if (clen >= sizeof(node->comm)) clen = sizeof(node->comm) - 1;
        memcpy(node->comm, lparen + 1, clen);
        node->comm[clen] = '\0';
    }

    return 0;
}

static int cmp_proc_pid(const void *a, const void *b) {
    const ProcNode *pa = (const ProcNode *)a;
    const ProcNode *pb = (const ProcNode *)b;
    return (pa->pid > pb->pid) - (pa->pid < pb->pid);
}

static void render_subtree(const ProcNode *nodes, size_t count, size_t idx,
                           const char *prefix, int is_root, int is_last) {
    const ProcNode *cur = &nodes[idx];

    if (is_root) {
        printf("%s (pid %d, state %c)\n", cur->comm, (int)cur->pid, cur->state);
    } else {
        printf("%s%s%s (pid %d, state %c)\n",
               prefix, is_last ? "`-- " : "|-- ", cur->comm, (int)cur->pid, cur->state);
    }

    /* Count direct children */
    size_t child_total = 0;
    for (size_t i = 0; i < count; i++) {
        if (nodes[i].ppid == cur->pid && nodes[i].pid != cur->pid) {
            child_total++;
        }
    }
    if (child_total == 0) return;

    char next_prefix[512];
    if (is_root) {
        next_prefix[0] = '\0';
    } else {
        snprintf(next_prefix, sizeof(next_prefix), "%s%s",
                 prefix, is_last ? "    " : "|   ");
    }

    size_t seen = 0;
    for (size_t i = 0; i < count; i++) {
        if (nodes[i].ppid == cur->pid && nodes[i].pid != cur->pid) {
            seen++;
            render_subtree(nodes, count, i, next_prefix, 0, seen == child_total);
        }
    }
}

int proc_tree_print(pid_t root_pid) {
    DIR *dir = opendir("/proc");
    if (!dir) {
        perror("os-shell: opendir(/proc)");
        return 1;
    }

    size_t cap = 64, count = 0;
    ProcNode *nodes = malloc(cap * sizeof(ProcNode));
    if (!nodes) {
        closedir(dir);
        perror("malloc");
        return 1;
    }

    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (!isdigit((unsigned char)ent->d_name[0])) continue;
        char *end = NULL;
        long pid = strtol(ent->d_name, &end, 10);
        if (!end || *end != '\0' || pid <= 0) continue;

        ProcNode node;
        if (parse_proc_entry((pid_t)pid, &node) == 0) {
            if (count == cap) {
                cap *= 2;
                ProcNode *grown = realloc(nodes, cap * sizeof(ProcNode));
                if (!grown) {
                    free(nodes);
                    closedir(dir);
                    return 1;
                }
                nodes = grown;
            }
            nodes[count++] = node;
        }
    }
    closedir(dir);

    qsort(nodes, count, sizeof(ProcNode), cmp_proc_pid);

    size_t root_idx = count;
    for (size_t i = 0; i < count; i++) {
        if (nodes[i].pid == root_pid) {
            root_idx = i;
            break;
        }
    }

    if (root_idx == count) {
        fprintf(stderr, "os-shell: ptree: pid %d not found in /proc\n", (int)root_pid);
        free(nodes);
        return 1;
    }

    render_subtree(nodes, count, root_idx, "", 1, 1);
    free(nodes);
    return 0;
}
