#include "engine.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int gnugo_main(int argc, char **argv);

static pid_t pid;
static int to = -1, from = -1, serial, first_id, busy;
static char buf[16384];
static size_t used, got;
static char answer[ENGINE_REPLY];

int engine_child(void)
{
    char seed[24];
    snprintf(seed, sizeof seed, "%u", (unsigned)time(NULL) ^ (unsigned)getpid());
    char *argv[] = { "gnugo", "--mode", "gtp", "--quiet", "--seed", seed, NULL };
    return gnugo_main(6, argv);
}

void engine_stop(void)
{
    if (pid > 0) { kill(pid, SIGKILL); waitpid(pid, NULL, 0); }
    if (to >= 0) close(to);
    if (from >= 0) close(from);
    pid = 0; to = from = -1; busy = 0; used = 0;
}

static int start(void)
{
    int in[2], out[2];
    if (pid > 0) return 0;
    signal(SIGPIPE, SIG_IGN);
    if (pipe(in)) return -1;
    if (pipe(out)) { close(in[0]); close(in[1]); return -1; }
    pid = fork();
    if (pid == 0) {
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        int null = open("/dev/null", O_WRONLY);
        dup2(in[0], 0); dup2(out[1], 1);
        if (null >= 0) dup2(null, 2);
        for (int fd = 3; fd < 256; fd++) close(fd);
        if (nice(5) == -1) { /* не критично */ }
        execl("/proc/self/exe", "go", "--engine", (char *)NULL);
        _exit(127);
    }
    close(in[0]); close(out[1]);
    if (pid < 0) { close(in[1]); close(out[0]); pid = 0; return -1; }
    to = in[1]; from = out[0];
    fcntl(from, F_SETFL, O_NONBLOCK);
    return 0;
}

int engine_ask(const Game *g, int level, const char *cmd)
{
    static char msg[GO_MAX_MOVES * 16 + GO_POINTS * 12 + 512];
    char name[8];
    if (busy) engine_stop();
    if (start()) return -1;
    int n = sprintf(msg, "boardsize %d\nclear_board\nkomi %.1f\nlevel %d\n", g->size, g->komi, level);
    if (g->handicap) n += sprintf(msg + n, "fixed_handicap %d\n", g->handicap);
    else for (int p = 0; p < g->size * g->size; p++) {
        if (!g->start.at[p]) continue;
        point_name(g->size, p, name);
        n += sprintf(msg + n, "play %c %s\n", g->start.at[p] == BLACK_STONE ? 'b' : 'w', name);
    }
    int color = g->start.turn;
    for (int i = 0; i < g->count; i++, color = OTHER(color)) {
        point_name(g->size, g->moves[i], name);
        n += sprintf(msg + n, "play %c %s\n", color == BLACK_STONE ? 'b' : 'w', name);
    }
    first_id = serial + 1;
    got = 0; answer[0] = 0;
    char list[160];
    snprintf(list, sizeof list, "%s", cmd);
    for (char *c = strtok(list, ";"); c; c = strtok(NULL, ";")) n += sprintf(msg + n, "%d %s\n", ++serial, c);
    used = 0;
    for (int off = 0; off < n;) {
        ssize_t w = write(to, msg + off, n - off);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) { engine_stop(); return -1; }
        off += w;
    }
    busy = 1;
    return 0;
}

int engine_busy(void) { return busy; }

int engine_poll(char *reply, size_t n)
{
    if (!busy) return ENGINE_IDLE;
    for (;;) {
        ssize_t r = read(from, buf + used, sizeof buf - 1 - used);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && errno == EAGAIN) break;
        if (r <= 0) { engine_stop(); return ENGINE_FAIL; }
        used += r;
        buf[used] = 0;
        if (used == sizeof buf - 1) break;
    }
    buf[used] = 0;
    /* Відповіді розділені порожнім рядком; наша остання має номер serial. */
    char *p = buf, *end;
    while ((end = strstr(p, "\n\n"))) {
        *end = 0;
        while (*p == '\n') p++;
        if (*p == '?') { engine_stop(); return ENGINE_FAIL; }
        int id = 0, off = 0;
        if (sscanf(p, "=%d%n", &id, &off) == 1 && id >= first_id) {
            p += off;
            while (*p == ' ') p++;
            got += snprintf(answer + got, sizeof answer - got, "%s%s", id > first_id ? "|" : "", p);
            if (got >= sizeof answer) got = sizeof answer - 1;
            if (id == serial) {
                snprintf(reply, n, "%s", answer);
                busy = 0; used = 0;
                return ENGINE_DONE;
            }
        }
        p = end + 2;
    }
    used = strlen(p);
    memmove(buf, p, used + 1);
    return ENGINE_WAIT;
}
