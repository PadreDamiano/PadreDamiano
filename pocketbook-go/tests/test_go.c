/* Перевірка правил, уроків, SGF і рушія. Наш рахунок звіряється з GNU Go. */
#include "go.h"
#include "engine.h"
#include "lessons.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, checks;
#define OK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static int P(int size, const char *s) { return point_parse(size, s); }

static int ask(const Game *g, int level, const char *cmd, char *r, size_t n)
{
    if (engine_ask(g, level, cmd)) return ENGINE_FAIL;
    int s;
    while ((s = engine_poll(r, n)) == ENGINE_WAIT) usleep(2000);
    return s;
}

static void rules(void)
{
    Board b;
    board_init(&b, 9);
    const char *seq[] = { "D5", "E5", "E6", "F6", "E4", "F4", "A1", "G5" };
    for (int i = 0; i < 8; i++) OK(board_play(&b, P(9, seq[i])) == 0, "%s", seq[i]);
    OK(board_play(&b, P(9, "F5")) == 1, "ko capture");
    OK(b.ko == P(9, "E5") && board_play(&b, P(9, "E5")) == -1, "ko retake");
    board_play(&b, P(9, "J9")); board_play(&b, P(9, "J1"));
    OK(board_play(&b, P(9, "E5")) == 1, "ko after threat");
    OK(b.captures[1] == 1 && b.captures[2] == 1, "captures");
    OK(P(19, "T19") == 18 && P(9, "J1") == 80 && P(9, "I1") == GO_NONE && P(9, "K1") == GO_NONE, "names");
    for (int p = 0; p < 361; p++) { char s[8]; point_name(19, p, s); OK(P(19, s) == p, "%s", s); }

    Game g; game_init(&g, 9, MODE_TWO, 1, 5, 0);
    game_play(&g, P(9, "E5")); game_play(&g, GO_PASS); game_play(&g, P(9, "E4"));
    OK(!game_over(&g), "over");
    game_truncate(&g, 1);
    OK(g.count == 1 && g.board.at[P(9, "E4")] == 0 && g.board.turn == WHITE_STONE, "undo");
}

static void lesson_check(void)
{
    for (int l = 0; l < lesson_count; l++) for (int s = 0; s < lessons[l].count; s++) {
        const Step *st = &lessons[l].steps[s];
        Board b; board_init(&b, 9);
        for (int r = 0; r < 9; r++) {
            OK(st->rows[r] && strlen(st->rows[r]) == 9, "%s/%d row %d", lessons[l].title, s, r);
            for (int c = 0; c < 9; c++) b.at[r * 9 + c] = st->rows[r][c] == 'X' ? 1 : st->rows[r][c] == 'O' ? 2 : 0;
        }
        for (int p = 0; p < 81; p++) if (b.at[p]) { int lib; board_chain(&b, p, 0, &lib); OK(lib > 0, "%s/%d dead stone", lessons[l].title, s); }
        if (!st->answer) continue;
        OK(st->done != NULL, "done text");
        char tmp[64]; strcpy(tmp, st->answer);
        for (char *a = strtok(tmp, " "); a; a = strtok(NULL, " ")) {
            Board t = b;
            int got = board_play(&t, P(9, a));
            OK(got == st->captures, "%s/%d %s captures %d", lessons[l].title, s, a, got);
        }
        /* у завданнях на захоплення не має бути інших розв'язків */
        if (st->captures) for (int p = 0; p < 81; p++) {
            Board t = b; char nm[8]; point_name(9, p, nm);
            if (board_play(&t, p) > 0) OK(!strcmp(nm, st->answer), "%s/%d also %s", lessons[l].title, s, nm);
        }
    }
    /* заборонений хід з уроку справді заборонений */
    for (int l = 0; l < lesson_count; l++) if (!strcmp(lessons[l].title, "Заборонені ходи")) {
        Board b; board_init(&b, 9);
        for (int i = 0; i < 81; i++) { char c = lessons[l].steps[0].rows[i / 9][i % 9]; b.at[i] = c == 'X' ? 1 : c == 'O' ? 2 : 0; }
        OK(!board_legal(&b, P(9, "E5")), "suicide");
    }
}

static void mark_dead(const Game *g, char *r, unsigned char *dead)
{
    memset(dead, 0, GO_POINTS);
    for (char *t = strtok(r, " \n"); t; t = strtok(NULL, " \n")) { int p = P(g->size, t); if (p >= 0) dead[p] = 1; }
}

static void selfplay(int size, int level, int ha)
{
    Game g; char r[4096], name[8];
    game_init(&g, size, MODE_ENGINE, 1, level, ha);
    if (ha) {
        int pts[9], n = handicap_points(size, ha, pts);
        OK(ask(&g, level, "list_stones black", r, sizeof r) == ENGINE_DONE, "list");
        int found = 0; for (char *t = strtok(r, " \n"); t; t = strtok(NULL, " \n")) for (int i = 0; i < n; i++) found += pts[i] == P(size, t);
        OK(found == ha, "handicap %d on %d: %d", ha, size, found);
    }
    while (!game_over(&g) && g.count < 700) {
        int s = ask(&g, level, g.board.turn == 1 ? "genmove b" : "genmove w", r, sizeof r);
        OK(s == ENGINE_DONE, "engine state %d at %d", s, g.count);
        if (s != ENGINE_DONE || !strncasecmp(r, "resign", 6)) break;
        int p = P(size, r);
        if (game_play(&g, p) < 0) { OK(0, "illegal by our rules: %s", r); break; }
    }
    /* дошка збігається з дошкою рушія */
    for (int c = 1; c <= 2; c++) {
        ask(&g, level, c == 1 ? "list_stones black" : "list_stones white", r, sizeof r);
        int n = 0, all = 0;
        for (char *t = strtok(r, " \n"); t; t = strtok(NULL, " \n")) { int p = P(size, t); n++; OK(p >= 0 && g.board.at[p] == c, "stone %s", t); }
        for (int p = 0; p < size * size; p++) all += g.board.at[p] == c;
        OK(n == all, "stones %d %d", n, all);
    }
    unsigned char dead[GO_POINTS]; Score sc; char mine[16] = "";
    ask(&g, level, "final_status_list dead", r, sizeof r); mark_dead(&g, r, dead);
    score_count(&g.board, dead, game_komi(&g), &sc); score_result(&sc, mine, sizeof mine);
    ask(&g, level, "final_score", r, sizeof r);
    printf("size %d level %d ha %d: %d ходів, ми %s, GNU Go %s\n", size, level, ha, g.count, mine, r);
    if (game_over(&g)) OK(!strcmp(mine, r), "score %s vs %s", mine, r);

    char path[64]; snprintf(path, sizeof path, "/tmp/go-test-%d.sgf", getpid());
    strcpy(g.result, mine);
    OK(!sgf_save(&g, path, "2026-12-23"), "save");
    Game h; memset(&h, 0, sizeof h);
    OK(!sgf_load(&h, path) && !memcmp(&g, &h, sizeof g), "sgf round trip");
    unlink(path);
    (void)name;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--engine")) return engine_child();
    if (argc == 4) selfplay(atoi(argv[1]), atoi(argv[2]), atoi(argv[3]));
    else {
        rules(); lesson_check();
        Game g; char r[256];
        game_init(&g, 9, MODE_ENGINE, 1, 10, 0);
        OK(!engine_ask(&g, 10, "genmove b") && engine_busy(), "ask"); engine_stop(); OK(!engine_busy(), "cancel");
        OK(ask(&g, 1, "reg_genmove b", r, sizeof r) == ENGINE_DONE && P(9, r) >= 0, "after cancel");
        OK(ask(&g, 1, "nonsense", r, sizeof r) == ENGINE_FAIL, "error reported");
        OK(ask(&g, 1, "reg_genmove b", r, sizeof r) == ENGINE_DONE, "recovers");
        Game bad; char p[] = "/tmp/go-bad-XXXXXX"; int fd = mkstemp(p);
        if (write(fd, "(;SZ[9];B[ee];W[e", 17) != 17) return 2;
        close(fd); OK(sgf_load(&bad, p) < 0, "truncated sgf rejected"); unlink(p);
    }
    engine_stop();
    printf("%d перевірок, помилок: %d\n", checks, fails);
    return fails != 0;
}
