/* Перевірка правил, уроків, SGF і рушія. Наш рахунок звіряється з GNU Go. */
#include "go.h"
#include "engine.h"
#include "lessons.h"
#include "problems.h"
#include "explain.h"
#include "weak.h"
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, checks, asks;
static double spent, slowest;
#define OK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static int P(int size, const char *s) { return point_parse(size, s); }

static int ask(const Game *g, int level, const char *cmd, char *r, size_t n)
{
    if (engine_ask(g, level, cmd)) return ENGINE_FAIL;
    int s;
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    while ((s = engine_poll(r, n)) == ENGINE_WAIT) usleep(500);
    clock_gettime(CLOCK_MONOTONIC, &b);
    if (strstr(cmd, "genmove")) {
        double t = b.tv_sec - a.tv_sec + (b.tv_nsec - a.tv_nsec) / 1e9;
        spent += t; asks++; if (t > slowest) slowest = t;
    }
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

/* Проходить усі гілки: ходи законні; «good» завжди доводить до розв'язку. */
static int walk(const Problem *p, int n, Board b, const char *name, int idx)
{
    int leaves = 0;
    for (int c = p->nodes[n].child; c; c = p->nodes[c].next) {
        Board t = b;
        t.turn = p->nodes[c].color;
        int r = board_play(&t, p->nodes[c].move);
        if (r < 0) { char m[8]; point_name(b.size, p->nodes[c].move, m); printf("  %s %d: незаконний хід %s у гілці\n", name, idx + 1, m); leaves -= 100000; continue; }
        leaves += p->nodes[c].right + walk(p, c, t, name, idx);
    }
    return leaves;
}

/* Пояснення є до кожної задачі й до кожного хибного ходу; усі ходи на діаграмах законні. */
static int explain_check(const Problem *p, const char *name, int idx, int show)
{
    int bad = 0;
    Page *g;
    int n = explain_build(p, 0, GO_NONE, &g);
    if (n < 1) { printf("  %s %d: немає пояснення\n", name, idx + 1); bad++; }
    for (int i = 0; i < n; i++) {
        Board b = g[i].base;
        for (int k = 0; k < g[i].count; k++) {
            b.turn = g[i].color[k];
            if (g[i].move[k] >= 0 && board_play(&b, g[i].move[k]) < 0) { printf("  %s %d: незаконний хід на сторінці %d\n", name, idx + 1, i + 1); bad++; }
        }
        if (!g[i].count || !g[i].title[0] || strlen(g[i].text) < 10 || strlen(g[i].text) + 8 > sizeof g[i].text) { printf("  %s %d: порожня або задовга сторінка\n", name, idx + 1); bad++; }
        if (show) printf("--- %s %d, сторінка %d/%d: %s\n%s\n", name, idx + 1, i + 1, n, g[i].title, g[i].text);
    }
    free(g);
    for (int k = 1; k < p->count; k++) if (!p->nodes[k].good && p->nodes[k].color == p->start.turn) {
        n = explain_build(p, k, GO_NONE, &g);
        if (n < 2 || strncmp(g[0].title, "Ваш хід", strlen("Ваш хід"))) { printf("  %s %d: немає пояснення до помилки\n", name, idx + 1); bad++; k = p->count; }
        free(g);
    }
    n = explain_build(p, 0, p->start.size * p->start.size / 2, &g);
    if (n < 2) bad++;
    free(g);
    return bad;
}

static void pack_check(Collection *c, const char *name, int turns)
{
    int bad = 0, tree_bad = 0;
    for (int i = 0; i < c->count; i++) for (int turn = 0; turn < turns; turn++) {
        Problem p;
        if (problem_load(&p, c, i, turn)) { printf("  %s %d: не читається\n", name, i + 1); bad++; continue; }
        Board b = p.start;
        for (int q = 0; q < b.size * b.size; q++) if (b.at[q]) { int l; board_chain(&b, q, 0, &l); if (!l) { printf("  %s %d: камінь без дихання\n", name, i + 1); bad++; break; } }
        if (walk(&p, 0, b, name, i) <= 0) tree_bad++;
        /* розв'язуємо так, як це робить екран: гравець іде хорошими ходами */
        int n = 0, solved = 0;
        for (int guard = 0; guard < 200 && !solved; guard++) {
            int m = 0;
            for (int k = p.nodes[n].child; k; k = p.nodes[k].next) if (p.nodes[k].good) { m = k; break; }
            if (!m) break;
            int same = problem_child(&p, n, p.nodes[m].move);
            b.turn = p.nodes[same].color;
            if (p.nodes[same].move < 0 || board_play(&b, p.nodes[same].move) < 0) break;
            n = same;
            if (p.nodes[n].right) { solved = 1; break; }
            if (!(n = problem_reply(&p, n))) break;
            b.turn = p.nodes[n].color;
            if (board_play(&b, p.nodes[n].move) < 0) break;
            solved = p.nodes[n].right;
        }
        if (!solved) { printf("  %s %d: не розв'язується\n", name, i + 1); bad++; }
        if (!turn) bad += explain_check(&p, name, i, 0);
        problem_free(&p);
    }
    OK(bad == 0, "%s: %d", name, bad);
    printf("%s: %d задач, усі розв'язуються: %s, гілок із незаконними ходами: %d\n", name, c->count, bad ? "ні" : "так", tree_bad);
}

static void levels(int a, int b, int games, int size)
{
    int won = 0; long total = 0;
    for (int k = 0; k < games; k++) {
        Game g; char r[4096]; int A = k % 2 ? WHITE_STONE : BLACK_STONE;
        game_init(&g, size, MODE_ENGINE, 1, 5, 0);
        int res = 0;
        while (!game_over(&g) && g.count < 500) {
            int lv = g.board.turn == A ? a : b;
            if (ask(&g, engine_effort(lv), g.board.turn == 1 ? "genmove b" : "genmove w", r, sizeof r) != ENGINE_DONE) { OK(0, "engine"); return; }
            if (!strncasecmp(r, "resign", 6)) { res = OTHER(g.board.turn); break; }
            if (game_play(&g, weaken(&g.board, P(size, r), lv)) < 0) { OK(0, "illegal %s", r); return; }
        }
        if (!res) { ask(&g, 1, "final_score", r, sizeof r); res = r[0] == 'B' ? 1 : 2; }
        won += res == A; total += g.count;
    }
    printf("рівень %d проти %d на %d: %d з %d (ходів у середньому %ld)\n", a, b, size, won, games, total / games);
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
    score_count(&g.board, dead, g.komi, &sc); score_result(&sc, mine, sizeof mine);
    ask(&g, level, "final_score", r, sizeof r);
    printf("size %d level %d ha %d: %d ходів, ми %s, GNU Go %s; хід у середньому %.2f с, найдовший %.2f с\n",
           size, level, ha, g.count, mine, r, spent / (asks ? asks : 1), slowest);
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
    srand(time(NULL) ^ getpid());
    if (argc == 5) levels(atoi(argv[1]), atoi(argv[2]), atoi(argv[3]), atoi(argv[4]));
    else if (argc == 2) { Collection c; OK(!collection_open(&c, argv[1]), "%s", argv[1]); if (!fails) { pack_check(&c, argv[1], 1); collection_close(&c); } }
    else if (argc == 3) {                        /* показати пояснення: файл або номер вбудованої збірки, номер задачі */
        Collection c; Problem p; int i = atoi(argv[2]) - 1, l = atoi(argv[1]);
        if (l >= 1 && l <= 3 ? collection_text(&c, bank[l - 1]) : collection_open(&c, argv[1])) return 1;
        if (problem_load(&p, &c, i, 0)) return 1;
        printf("%s\n", p.nodes[0].text ? p.nodes[0].text : ""); explain_check(&p, argv[1], i, 1);
        return 0;
    }
    else if (argc == 4) selfplay(atoi(argv[1]), atoi(argv[2]), atoi(argv[3]));
    else {
        rules(); lesson_check();
        for (int i = 0; i < BANK_LEVELS; i++) { Collection c; OK(!collection_text(&c, bank[i]), "bank"); pack_check(&c, bank_names[i], 8); collection_close(&c); }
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
