#include "go.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static int neighbours(int size, int p, int *out)
{
    int r = p / size, c = p % size, n = 0;
    if (r > 0) out[n++] = p - size;
    if (r < size - 1) out[n++] = p + size;
    if (c > 0) out[n++] = p - 1;
    if (c < size - 1) out[n++] = p + 1;
    return n;
}

void board_init(Board *b, int size)
{
    memset(b, 0, sizeof *b);
    b->size = size;
    b->ko = GO_NONE;
    b->turn = BLACK_STONE;
}

int board_chain(const Board *b, int point, int *out, int *liberties)
{
    unsigned char seen[GO_POINTS] = {0};
    int own[GO_POINTS], nb[4], n = 0, libs = 0;
    int color = b->at[point];
    if (!out) out = own;
    out[n++] = point;
    seen[point] = 1;
    for (int i = 0; i < n; i++) {
        int k = neighbours(b->size, out[i], nb);
        while (k--) {
            int q = nb[k];
            if (seen[q]) continue;
            if (b->at[q] == EMPTY) { seen[q] = 1; libs++; }
            else if (b->at[q] == color) { seen[q] = 1; out[n++] = q; }
        }
    }
    if (liberties) *liberties = libs;
    return n;
}

int board_play(Board *b, int point)
{
    if (point == GO_PASS) { b->ko = GO_NONE; b->turn = OTHER(b->turn); return 0; }
    if (point < 0 || point >= b->size * b->size || b->at[point] != EMPTY || point == b->ko)
        return -1;
    int me = b->turn, nb[4], chain[GO_POINTS], libs, taken = 0, last = GO_NONE;
    b->at[point] = me;
    int k = neighbours(b->size, point, nb);
    for (int i = 0; i < k; i++) {
        if (b->at[nb[i]] != OTHER(me)) continue;
        int n = board_chain(b, nb[i], chain, &libs);
        if (libs) continue;
        for (int j = 0; j < n; j++) b->at[chain[j]] = EMPTY;
        taken += n;
        last = nb[i];
    }
    int n = board_chain(b, point, NULL, &libs);
    if (!libs) { b->at[point] = EMPTY; return -1; }     /* самогубство */
    b->ko = (taken == 1 && n == 1 && libs == 1) ? last : GO_NONE;
    b->captures[me] += taken;
    b->turn = OTHER(me);
    return taken;
}

int board_atari(const Board *b, int color)
{
    for (int p = 0; p < b->size * b->size; p++) {
        int libs;
        if (b->at[p] != color) continue;
        board_chain(b, p, NULL, &libs);
        if (libs == 1) return p;
    }
    return GO_NONE;
}

int board_legal(const Board *b, int point)
{
    Board t = *b;
    return board_play(&t, point) >= 0;
}

int max_handicap(int size) { return size >= 13 ? 9 : 4; }

/* Стандартні точки фори, той самий порядок, що й у GTP fixed_handicap. */
int handicap_points(int size, int n, int *out)
{
    int lo = size >= 13 ? 3 : 2, hi = size - 1 - lo, mid = size / 2, k = 0;
    if (n < 2 || n > max_handicap(size)) return 0;
#define P(r, c) out[k++] = (r) * size + (c)
    P(hi, lo); P(lo, hi);
    if (n >= 3) P(lo, lo);
    if (n >= 4) P(hi, hi);
    if (n == 5 || n == 7 || n == 9) P(mid, mid);
    if (n >= 6) { P(mid, lo); P(mid, hi); }
    if (n >= 8) { P(lo, mid); P(hi, mid); }
#undef P
    return k;
}

void game_init(Game *g, int size, int mode, int human, int level, int handicap)
{
    memset(g, 0, sizeof *g);
    g->size = size; g->mode = mode; g->human = human; g->level = level;
    g->handicap = handicap >= 2 && handicap <= max_handicap(size) ? handicap : 0;
    g->komi = g->handicap ? 0.5 : 6.5;
    int pts[9], n = handicap_points(size, g->handicap, pts);
    board_init(&g->start, size);
    for (int i = 0; i < n; i++) g->start.at[pts[i]] = BLACK_STONE;
    if (n) g->start.turn = WHITE_STONE;
    g->board = g->start;
}

int game_play(Game *g, int point)
{
    if (g->count >= GO_MAX_MOVES) return -1;
    int r = board_play(&g->board, point);
    if (r >= 0) { g->moves[g->count++] = point; g->result[0] = 0; }
    return r;
}

void game_truncate(Game *g, int count)
{
    if (count < 0) count = 0;
    if (count < g->count) g->count = count;
    g->result[0] = 0;
    g->board = g->start;
    for (int i = 0; i < g->count; i++) board_play(&g->board, g->moves[i]);
}

int game_over(const Game *g)
{
    return g->count >= 2 && g->moves[g->count - 1] == GO_PASS && g->moves[g->count - 2] == GO_PASS;
}

int game_last(const Game *g) { return g->count ? g->moves[g->count - 1] : GO_NONE; }

/* Японський рахунок: територія + полонені + мертві камені. */
void score_count(const Board *b, const unsigned char *dead, double komi, Score *s)
{
    Board t = *b;
    int total = b->size * b->size, nb[4], region[GO_POINTS];
    unsigned char seen[GO_POINTS] = {0};
    memset(s, 0, sizeof *s);
    s->prisoners[1] = b->captures[1];
    s->prisoners[2] = b->captures[2];
    for (int p = 0; p < total; p++)
        if (dead && dead[p] && t.at[p]) { s->prisoners[OTHER(t.at[p])]++; t.at[p] = EMPTY; }
    for (int p = 0; p < total; p++) {
        if (t.at[p] || seen[p]) continue;
        int n = 0, touch = 0;
        region[n++] = p; seen[p] = 1;
        for (int i = 0; i < n; i++) {
            int k = neighbours(t.size, region[i], nb);
            while (k--) {
                int q = nb[k];
                if (t.at[q]) touch |= t.at[q];
                else if (!seen[q]) { seen[q] = 1; region[n++] = q; }
            }
        }
        if (touch != BLACK_STONE && touch != WHITE_STONE) continue;
        s->territory[touch] += n;
        for (int i = 0; i < n; i++) s->owner[region[i]] = touch;
    }
    s->total[1] = s->territory[1] + s->prisoners[1];
    s->total[2] = s->territory[2] + s->prisoners[2] + komi;
}

void score_result(const Score *s, char *out, size_t n)
{
    double d = s->total[1] - s->total[2];
    if (d == 0) { snprintf(out, n, "0"); return; }
    snprintf(out, n, "%c+%.1f", d > 0 ? 'B' : 'W', d > 0 ? d : -d);
}

void point_name(int size, int p, char *out)
{
    if (p < 0) { strcpy(out, "pass"); return; }
    int c = p % size;
    sprintf(out, "%c%d", 'A' + c + (c >= 8), size - p / size);
}

int point_parse(int size, const char *s)
{
    if (!strncasecmp(s, "pass", 4)) return GO_PASS;
    int c = toupper((unsigned char)s[0]);
    if (c < 'A' || c > 'Z' || c == 'I') return GO_NONE;
    c -= 'A' + (c > 'I');
    int row = atoi(s + 1);
    if (c >= size || row < 1 || row > size) return GO_NONE;
    return (size - row) * size + c;
}

/* ---- SGF ---- */

static void put_text(FILE *f, const char *s)
{
    for (; *s; s++) { if (*s == ']' || *s == '\\') fputc('\\', f); fputc(*s, f); }
}

static void put_stones(FILE *f, const Board *b, int color)
{
    int any = 0;
    for (int p = 0; p < b->size * b->size; p++) {
        if (b->at[p] != color) continue;
        fprintf(f, "%s[%c%c]", any++ ? "" : color == BLACK_STONE ? "AB" : "AW", 'a' + p % b->size, 'a' + p / b->size);
    }
}

int sgf_save(const Game *g, const char *path, const char *date)
{
    char tmp[512], bak[512], eng[40];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    snprintf(bak, sizeof bak, "%s.bak", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    snprintf(eng, sizeof eng, "GNU Go 3.8 (%d)", g->level);
    const char *names[3] = { "", g->name[1][0] ? g->name[1] : "Чорні", g->name[2][0] ? g->name[2] : "Білі" };
    if (g->mode == MODE_ENGINE) { names[g->human] = "Гравець"; names[OTHER(g->human)] = eng; }
    fprintf(f, "(;GM[1]FF[4]CA[UTF-8]AP[PocketBook Go]RU[Japanese]SZ[%d]KM[%.1f]PB[", g->size, g->komi);
    put_text(f, names[1]); fputs("]PW[", f); put_text(f, names[2]); fputc(']', f);
    /* власні поля, щоб продовжити партію після перезапуску */
    fprintf(f, "XM[%d]XH[%d]XL[%d]XC[%d]", g->mode, g->human, g->level, g->counted);
    if (date && *date) fprintf(f, "DT[%s]", date);
    if (g->result[0]) { fputs("RE[", f); put_text(f, g->result); fputc(']', f); }
    if (g->handicap) fprintf(f, "HA[%d]", g->handicap);
    put_stones(f, &g->start, BLACK_STONE);
    put_stones(f, &g->start, WHITE_STONE);
    int color = g->start.turn;
    fprintf(f, "PL[%c]", color == BLACK_STONE ? 'B' : 'W');
    for (int i = 0; i < g->count; i++, color = OTHER(color)) {
        fprintf(f, "%s;%c[", i % 10 ? "" : "\n", color == BLACK_STONE ? 'B' : 'W');
        if (g->moves[i] >= 0)
            fprintf(f, "%c%c", 'a' + g->moves[i] % g->size, 'a' + g->moves[i] / g->size);
        fputc(']', f);
    }
    fputs(")\n", f);
    int bad = ferror(f) | fflush(f);
    fsync(fileno(f));
    bad |= fclose(f);
    if (bad) { unlink(tmp); return -1; }
    /* На FAT заміна файлу не миттєва: до її кінця попередня копія лишається в .bak. */
    unlink(bak);
    int had = !rename(path, bak);
    if (rename(tmp, path)) { if (had) rename(bak, path); unlink(tmp); return -1; }
    if (had) unlink(bak);
    return 0;
}

/* Читає головну лінію партії; варіанти пропускає. */
int sgf_load(Game *g, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    int size = 19, mode = MODE_TWO, human = BLACK_STONE, level = 5, ha = 0, counted = 0, pl = 0;
    int started = 0, c, ok = 0, kn = 0, has_komi = 0, stones = 0;
    double komi = 0;
    char key[8] = "", val[256], result[16] = "", name[3][48] = { "" };
    static unsigned char setup[GO_MAX][GO_MAX];
    memset(setup, 0, sizeof setup);
#define BEGIN(first) do { \
        game_init(g, size, mode, human, level, ha); started = 1; \
        if (stones) { \
            g->handicap = 0; \
            for (int p = 0; p < size * size; p++) { \
                g->handicap |= setup[p / size][p % size] != g->start.at[p]; \
                g->start.at[p] = setup[p / size][p % size]; \
            } \
            g->handicap = g->handicap ? 0 : ha; \
        } \
        g->start.turn = pl ? pl : (first); g->board = g->start; \
        if (has_komi) g->komi = komi; \
        g->counted = counted; memcpy(g->name, name, sizeof name); \
    } while (0)
    while ((c = fgetc(f)) != EOF) {
        if (c == ')') { ok = 1; break; }
        if (isupper(c)) { if (kn < 7) { key[kn++] = c; key[kn] = 0; } continue; }
        if (c != '[') continue;
        int n = 0;
        while ((c = fgetc(f)) != EOF && c != ']') {
            if (c == '\\') c = fgetc(f);
            if (n < (int)sizeof val - 1) val[n++] = c;
        }
        if (c == EOF) break;
        val[n] = 0; kn = 0;
        int v = atoi(val);
        if (!strcmp(key, "SZ")) size = v;
        else if (!strcmp(key, "KM")) { komi = atof(val); has_komi = komi > -100 && komi < 100; }
        else if (!strcmp(key, "XM")) mode = v == MODE_ENGINE ? MODE_ENGINE : MODE_TWO;
        else if (!strcmp(key, "XH")) human = v == WHITE_STONE ? WHITE_STONE : BLACK_STONE;
        else if (!strcmp(key, "XL")) level = v < 1 ? 1 : v > 10 ? 10 : v;
        else if (!strcmp(key, "XC")) counted = v == 1;
        else if (!strcmp(key, "HA")) ha = v;
        else if (!strcmp(key, "PL") && !started) pl = val[0] == 'W' || val[0] == 'w' ? WHITE_STONE : BLACK_STONE;
        else if (!strcmp(key, "PB") || !strcmp(key, "PW")) {
            int w = key[1] == 'B' ? 1 : 2, k = n < 47 ? n : 47;
            while (k > 0 && k < n && (val[k] & 0xc0) == 0x80) k--;      /* не різати літеру UTF-8 */
            memcpy(name[w], val, k); name[w][k] = 0;
        }
        else if (!strcmp(key, "RE")) snprintf(result, sizeof result, "%.15s", val);
        else if ((!strcmp(key, "AB") || !strcmp(key, "AW")) && !started && n >= 2) {
            int x0 = val[0] - 'a', y0 = val[1] - 'a', x1 = x0, y1 = y0;
            if (n == 5 && val[2] == ':') { x1 = val[3] - 'a'; y1 = val[4] - 'a'; }
            if (x0 < 0 || y0 < 0 || x1 >= GO_MAX || y1 >= GO_MAX) break;
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++)
                setup[y][x] = key[1] == 'B' ? BLACK_STONE : WHITE_STONE;
            stones = 1;
        }
        else if (!strcmp(key, "B") || !strcmp(key, "W")) {
            if (size != 9 && size != 13 && size != 19) break;
            int color = key[0] == 'B' ? BLACK_STONE : WHITE_STONE;
            if (!started) BEGIN(color);
            int p = GO_PASS;
            if (n == 2 && strcmp(val, "tt")) {
                int x = val[0] - 'a', y = val[1] - 'a';
                if (x < 0 || y < 0 || x >= size || y >= size) break;
                p = y * size + x;
            }
            if (color != g->board.turn) game_play(g, GO_PASS);
            if (game_play(g, p) < 0) break;
        }
    }
    fclose(f);
    if (!ok || (size != 9 && size != 13 && size != 19)) return -1;
    if (!started) BEGIN(ha >= 2 ? WHITE_STONE : BLACK_STONE);
#undef BEGIN
    if (mode == MODE_ENGINE) memset(g->name, 0, sizeof g->name);
    else for (int i = 1; i < 3; i++) if (!strcmp(g->name[i], i == 1 ? "Чорні" : "Білі")) memset(g->name[i], 0, sizeof g->name[i]);
    strcpy(g->result, result);
    return 0;
}
