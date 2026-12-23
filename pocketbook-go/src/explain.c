#include "explain.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int has_cyrillic(const char *s)
{
    for (; s && *s; s++) if ((*s & 0xfe) == 0xd0) return 1;
    return 0;
}

static void add(char *out, size_t n, const char *fmt, ...)
{
    size_t k = strlen(out);
    va_list a;
    va_start(a, fmt);
    if (k < n) vsnprintf(out + k, n - k, fmt, a);
    va_end(a);
}

static const char *stones(int n)
{
    static char s[4][32]; static int i;
    i = (i + 1) % 4;
    const char *w = n % 10 == 1 && n % 100 != 11 ? "камінь" : n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14) ? "камені" : "каменів";
    snprintf(s[i], sizeof s[i], "%d %s", n, w);
    return s[i];
}

static const char *Who(int c) { return c == BLACK_STONE ? "Чорні" : "Білі"; }
static const char *who(int c) { return c == BLACK_STONE ? "чорні" : "білі"; }
static const char *to(int c) { return c == BLACK_STONE ? "чорним" : "білим"; }

static int sides(int size, int p, int out[4])
{
    int n = 0, r = p / size, c = p % size;
    if (r) out[n++] = p - size;
    if (r < size - 1) out[n++] = p + size;
    if (c) out[n++] = p - 1;
    if (c < size - 1) out[n++] = p + 1;
    return n;
}

/* Надійне око: сусіди свої, а кути зайняті своїми так, що зробити його хибним уже не можна. */
static int firm_eye(const Board *b, int p, int color)
{
    int s = b->size, near[4], n = sides(s, p, near), r = p / s, c = p % s, open = 0;
    if (b->at[p]) return 0;
    for (int i = 0; i < n; i++) if (b->at[near[i]] != color) return 0;
    for (int dy = -1; dy <= 1; dy += 2) for (int dx = -1; dx <= 1; dx += 2)
        if (r + dy >= 0 && r + dy < s && c + dx >= 0 && c + dx < s && b->at[(r + dy) * s + c + dx] != color) open++;
    return open <= (n == 4);
}

/* Перше надійне око кольору, якого не було в позиції old. */
static int new_eye(const Board *old, const Board *b, int around, int color)
{
    int s = b->size;
    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
        int r = around / s + dy, c = around % s + dx, p = r * s + c;
        if (r >= 0 && c >= 0 && r < s && c < s && p != around && firm_eye(b, p, color) && !firm_eye(old, p, color)) return p;
    }
    return GO_NONE;
}

/* Скільки різних груп кольору торкається точки. */
static int groups(const Board *b, int p, int color, int *size_sum, int *min_libs)
{
    int near[4], n = sides(b->size, p, near), count = 0, list[GO_POINTS];
    unsigned char seen[GO_POINTS] = { 0 };
    *size_sum = 0; *min_libs = 999;
    for (int i = 0; i < n; i++) if (b->at[near[i]] == color && !seen[near[i]]) {
        int libs, k = board_chain(b, near[i], list, &libs);
        for (int j = 0; j < k; j++) seen[list[j]] = 1;
        count++; *size_sum += k;
        if (libs < *min_libs) *min_libs = libs;
    }
    return count;
}

void explain_move(const Board *before, int move, int color, char *out, size_t n)
{
    int foe = OTHER(color), facts = 0, sum, libs, my_libs, my_size, s = before->size;
    char at[8];
    Board b = *before, f = *before;
    out[0] = 0;
    if (move < 0) return;
    b.turn = color; f.turn = foe; f.ko = GO_NONE;
#define FACT(...) do { if (facts < 2) { add(out, n, facts++ ? ", " : ""); add(out, n, __VA_ARGS__); } } while (0)
    int own = groups(before, move, color, &sum, &libs), saved = own && libs == 1 ? sum : 0;
    int took = board_play(&b, move);
    if (took < 0) return;
    my_size = board_chain(&b, move, NULL, &my_libs);
    int foe_took = board_play(&f, move);                    /* а якби сюди пішов суперник */
    if (took) FACT("забирають %s", stones(took));
    if (my_libs == 1 && !took) {
        int near[4], k = sides(s, move, near), inside = 1;
        for (int i = 0; i < k; i++) if (b.at[near[i]] == color) inside = 0;
        if (my_size == 1 && inside) FACT("жертвують камінь, щоб зіпсувати форму суперника");
        else FACT("самі лишаються з одним диханням (%s в атарі)", stones(my_size));
    }
    if (saved && my_libs > 1) FACT("виводять свої камені з атарі");
    else if (foe_took > 0 && my_libs > 1) FACT("не дають %s забрати %s", to(foe), stones(foe_took));
    int eye = new_eye(before, &b, move, color);
    if (eye >= 0) { point_name(s, eye, at); FACT("роблять око на %s", at); }
    if (foe_took >= 0) {
        eye = new_eye(before, &f, move, foe);
        if (eye >= 0) { point_name(s, eye, at); FACT("не дають %s зробити око на %s", to(foe), at); }
    }
    /* атарі: групи суперника, у яких щойно лишилося одне дихання */
    int near[4], k = sides(s, move, near), caught = 0, list[GO_POINTS];
    unsigned char seen[GO_POINTS] = { 0 };
    for (int i = 0; i < k; i++) if (b.at[near[i]] == foe && !seen[near[i]]) {
        int l, m = board_chain(&b, near[i], list, &l);
        for (int j = 0; j < m; j++) seen[list[j]] = 1;
        if (l == 1) caught += m;
    }
    if (caught) FACT("ставлять в атарі %s", stones(caught));
    if (own > 1) FACT("з'єднують свої камені");
    if (groups(before, move, foe, &sum, &libs) > 1 && foe_took >= 0) FACT("займають точку з'єднання %s", foe == BLACK_STONE ? "чорних" : "білих");
    if (!facts && groups(&b, move, foe, &sum, &libs) && libs <= 3) FACT("лишають суперникові %d дихання", libs);
#undef FACT
}

static int goal_kind(const Problem *p)      /* 1 вбити, 2 вижити, 0 невідомо: умова вбудованих задач */
{
    const char *t = p->nodes[0].text;
    if (!t) return 0;
    if (!strcmp(t, "Чорні починають і вбивають білих")) return 1;
    return strcmp(t, "Чорні починають і рятують свою групу") ? 0 : 2;
}

void explain_end(const Problem *p, int node, char *out, size_t n)
{
    const Node *d = &p->nodes[node];
    int kind = goal_kind(p);
    out[0] = 0;
    if (has_cyrillic(d->text)) snprintf(out, n, "%s", d->text);
    else if (kind == 1) snprintf(out, n, d->right ? "Тепер білі не зможуть зробити двох очей: група мертва." : "Тепер білі завжди встигнуть зробити два ока: група жива.");
    else if (kind == 2) snprintf(out, n, d->right ? "Тепер чорні завжди встигнуть зробити два ока: група жива." : "Тепер чорні не зможуть зробити двох очей: група мертва.");
    else if (d->text && d->text[0] && strcasecmp(d->text, "correct") && strcasecmp(d->text, "right")) snprintf(out, n, "%s", d->text);
}

/* Точки, куди суперник не може піти, бо втратить камені: часто саме це й вирішує. */
static void no_entry(const Problem *p, const Board *b, char *out, size_t n)
{
    int foe = OTHER(p->start.turn), found = 0, s = b->size;
    char at[8], list[64] = "";
    for (int q = 0; q < s * s && found < 3; q++) {
        int sum, libs;
        if (b->at[q] || firm_eye(b, q, foe) || !groups(b, q, foe, &sum, &libs) || sum < 2) continue;
        Board t = *b;
        t.turn = foe; t.ko = GO_NONE;
        int took = board_play(&t, q), l = 0, size = took < 0 ? 0 : board_chain(&t, q, NULL, &l);
        if (took > 0 || (took == 0 && (l > 1 || size < 3))) continue;
        point_name(s, q, at);
        add(list, sizeof list, "%s%s", found++ ? ", " : "", at);
    }
    if (found) add(out, n, " Піти на %s %s не можуть: бракує дихань.", list, who(foe));
}

/* Безумовне життя за Бенсоном: група живе, навіть якщо її власник більше не ходить.
   Повертає кількість очей (0 = безумовно не жива) і по одній точці з кожного. */
static int alive(const Board *b, int color, int eyes[8])
{
    int s = b->size * b->size, chain[GO_POINTS], region[GO_POINTS], nc = 0, nr = 0, near[4], stack[GO_POINTS];
    memset(chain, -1, sizeof chain); memset(region, -1, sizeof region);
    for (int p = 0; p < s; p++) {
        int mine = b->at[p] == color, *map = mine ? chain : region, id, top = 0;
        if (map[p] >= 0) continue;
        id = mine ? nc++ : nr++;
        map[p] = id; stack[top++] = p;
        while (top) {
            int q = stack[--top], k = sides(b->size, q, near);
            for (int i = 0; i < k; i++) if ((b->at[near[i]] == color) == mine && map[near[i]] < 0) { map[near[i]] = id; stack[top++] = near[i]; }
        }
    }
    static unsigned char touch[GO_POINTS][GO_POINTS], vital[GO_POINTS][GO_POINTS], cl[GO_POINTS], rl[GO_POINTS];
    for (int c = 0; c < nc; c++) { cl[c] = 1; for (int r = 0; r < nr; r++) { touch[c][r] = 0; vital[c][r] = 1; } }
    memset(rl, 1, sizeof rl);
    for (int p = 0; p < s; p++) if (region[p] >= 0) {
        int k = sides(b->size, p, near), r = region[p];
        unsigned char by[GO_POINTS] = { 0 };
        for (int i = 0; i < k; i++) if (chain[near[i]] >= 0) by[chain[near[i]]] = touch[chain[near[i]]][r] = 1;
        if (!b->at[p]) for (int c = 0; c < nc; c++) if (!by[c]) vital[c][r] = 0;
    }
    for (int again = 1; again;) {
        again = 0;
        for (int c = 0; c < nc; c++) if (cl[c]) {
            int v = 0;
            for (int r = 0; r < nr; r++) v += rl[r] && touch[c][r] && vital[c][r];
            if (v < 2) { cl[c] = 0; again = 1; }
        }
        for (int r = 0; r < nr; r++) if (rl[r]) for (int c = 0; c < nc; c++) if (touch[c][r] && !cl[c]) { rl[r] = 0; again = 1; break; }
    }
    int n = 0;
    for (int r = 0; r < nr && n < 8; r++) {
        int ok = 0;
        for (int c = 0; c < nc && rl[r]; c++) ok |= cl[c] && touch[c][r] && vital[c][r];
        if (!ok) continue;
        for (int p = 0; p < s; p++) if (region[p] == r && !b->at[p]) { eyes[n++] = p; break; }
    }
    return n >= 2 ? n : 0;
}

/* Чому група живе: очі, що вже є, або пара точок, з яких вистачить однієї. b: ходить суперник. */
static void why_alive(const Board *b, int color, char *out, size_t n)
{
    int eyes[8], good[GO_POINTS], count = 0, s = b->size * b->size, k = alive(b, color, eyes);
    char x[8], y[8];
    if (k) {
        point_name(b->size, eyes[0], x); point_name(b->size, eyes[1], y);
        add(out, n, " Очі %s: %s і %s.", color == BLACK_STONE ? "чорних" : "білих", x, y);
        return;
    }
    for (int p = 0; p < s; p++) if (!b->at[p]) {
        Board t = *b;
        t.turn = color; t.ko = GO_NONE;
        if (board_play(&t, p) >= 0 && alive(&t, color, eyes)) good[count++] = p;
    }
    /* рівноцінна пара: займе суперник одну, друга однаково дає два ока */
    for (int i = 0; i < count; i++) for (int j = i + 1; j < count; j++) {
        int both = 1;
        for (int side = 0; side < 2 && both; side++) {
            Board t = *b;
            t.turn = OTHER(color); t.ko = GO_NONE;
            if (board_play(&t, side ? good[j] : good[i]) < 0) continue;      /* суперник туди й не може */
            t.turn = color; t.ko = GO_NONE;
            both = board_play(&t, side ? good[i] : good[j]) >= 0 && alive(&t, color, eyes);
        }
        if (!both) continue;
        point_name(b->size, good[i], x); point_name(b->size, good[j], y);
        add(out, n, " Точки %s і %s рівноцінні: займуть одну, %s візьмуть другу.", x, y, who(color));
        return;
    }
}

static void why_dead(const Board *b, int color, char *out, size_t n)
{
    int found = 0, last = 0;
    char at[8];
    for (int p = 0; p < b->size * b->size; p++) if (firm_eye(b, p, color)) { found++; last = p; }
    point_name(b->size, last, at);
    if (found == 1) add(out, n, " Готове око в них лише одне: %s.", at);
    if (!found) add(out, n, " Готових очей у них немає.");
}

typedef struct { const Problem *p; Page *pages; int count; } Book;

static Page *new_page(Book *k, const Board *base, int first)
{
    if (k->count == EX_PAGES) return NULL;
    Page *g = &k->pages[k->count++];
    memset(g, 0, sizeof *g);
    g->base = *base; g->first = first;
    return g;
}

static void put(Page *g, int move, int color)
{
    if (g->count < EX_MOVES) { g->move[g->count] = move; g->color[g->count++] = color; }
}

/* Рядок про один хід. brief: лише якщо є що сказати. */
static void line(Page *g, const Problem *p, const Board *b, int node, int number, int end)
{
    const Node *d = &p->nodes[node];
    char fact[300], at[8];
    explain_move(b, d->move, d->color, fact, sizeof fact);
    point_name(b->size, d->move, at);
    if (d->move == GO_PASS) add(g->text, sizeof g->text, "%d. %s пасують.", number, Who(d->color));
    else add(g->text, sizeof g->text, fact[0] ? "%d. %s %s: %s." : "%d. %s %s.", number, Who(d->color), at, fact);
    if (!end && has_cyrillic(d->text)) add(g->text, sizeof g->text, " %s", d->text);
    add(g->text, sizeof g->text, "\n");
}

/* Приблизна кількість рядків на екрані: кирилична літера займає два байти. */
int explain_rows(const char *t, int width)
{
    int r = 0, w = 0;
    for (; *t; t++) {
        if (*t == '\n') { r++; w = 0; }
        else if ((*t & 0xc0) != 0x80 && ++w == width) { r++; w = 0; }
    }
    return r + (w > 0);
}

/* Записує гілку; каже, де на якій сторінці який хід. path: вузли по порядку, base: позиція перед path[0]. */
static void sequence(Book *k, const Board *base, int first, const int *path, int n, const char *title, const char *intro)
{
    const int chunk = 6;
    Board b = *base;
    int parts = n <= 7 ? 1 : (n + chunk - 1) / chunk;
    for (int part = 0, i = 0; part < parts; part++) {
        Page *g = new_page(k, &b, first + i);
        if (!g) return;
        int stop = parts == 1 || part == parts - 1 ? n : i + chunk;
        if (parts > 1) snprintf(g->title, sizeof g->title, "%s (%d з %d)", title, part + 1, parts);
        else snprintf(g->title, sizeof g->title, "%s", title);
        if (!part && intro) add(g->text, sizeof g->text, "%s\n", intro);
        for (; i < stop; i++) {
            const Node *d = &k->p->nodes[path[i]];
            line(g, k->p, &b, path[i], first + i, i == n - 1);
            put(g, d->move, d->color);
            b.turn = d->color;
            if (d->move >= 0) board_play(&b, d->move);
        }
        if (part == parts - 1) {
            char end[1200];
            explain_end(k->p, path[n - 1], end, sizeof end);
            if (!end[0]) snprintf(end, sizeof end, k->p->nodes[path[n - 1]].right ? "Мети досягнуто." : "Мети не досягнуто: порівняйте з розв'язком.");
            if (explain_rows(g->text, 56) + explain_rows(end, 56) > 13) {                  /* довгі слова автора: та сама діаграма ще раз */
                Page *more = new_page(k, &g->base, g->first);
                if (more) {
                    int c = more - k->pages;
                    k->pages[c] = *g;
                    snprintf(more->title, sizeof more->title, "%s: підсумок", title);
                    more->text[0] = 0;
                    g = more;
                }
            }
            add(g->text, sizeof g->text, "%s", end);
            int kind = goal_kind(k->p), right = k->p->nodes[path[n - 1]].right, me = k->p->start.turn;
            if (kind) {
                int side = kind == 1 ? OTHER(me) : me;                 /* чия група вирішується */
                b.turn = OTHER(b.turn);
                if ((kind == 1) == right) why_dead(&b, side, g->text, sizeof g->text);
                else why_alive(&b, side, g->text, sizeof g->text);
                if (kind == 1 && right) no_entry(k->p, &b, g->text, sizeof g->text);
            }
        }
        /* повторні ходи в ту саму точку на діаграмі не видно */
        for (int a = 0; a < g->count; a++) for (int c = 0; c < a; c++)
            if (g->move[a] >= 0 && g->move[a] == g->move[c]) {
                add(g->text, sizeof g->text, "\nХід %d стоїть на місці ходу %d.", g->first + a, g->first + c);
                break;
            }
    }
}

/* Продовжує гілку до кінця: хороші ходи, якщо вони ще є, інакше перша лінія автора. */
static int extend(const Problem *p, int *path, int n)
{
    while (n < EX_MOVES && !p->nodes[path[n - 1]].right) {
        int next = problem_reply(p, path[n - 1]);
        if (!next) break;
        path[n++] = next;
    }
    return n;
}

static int parent_of(const Problem *p, int node)
{
    for (int i = 0; i < p->count; i++) for (int c = p->nodes[i].child; c; c = p->nodes[c].next) if (c == node) return i;
    return 0;
}

static void advance(Board *b, const Node *d) { b->turn = d->color; if (d->move >= 0) board_play(b, d->move); }

int explain_build(const Problem *p, int failed, int stray, Page **pages)
{
    Book k = { p, malloc(EX_PAGES * sizeof(Page)), 0 };
    *pages = k.pages;
    if (!k.pages) return 0;
    int path[EX_MOVES + 1], way[EX_MOVES + 1], n = 0, me = p->start.turn, foe = OTHER(me);
    char at[8], title[120], intro[600] = "";

    int best = 0;
    for (int c = p->nodes[0].child; c && !best; c = p->nodes[c].next) if (p->nodes[c].good) best = c;
    if (!best) return 0;
    int key = p->nodes[best].move, wrong = 0, hits = 0;
    point_name(p->start.size, key, at);
    for (int c = p->nodes[0].child; c; c = p->nodes[c].next) if (!p->nodes[c].good) {
        int r = problem_reply(p, c);
        wrong++; hits += r && p->nodes[r].move == key;
    }

    /* 1. помилка самого гравця */
    if (failed || stray != GO_NONE) {
        for (int i = failed; i && n < EX_MOVES; i = parent_of(p, i)) way[n++] = i;
        for (int i = 0; i < n; i++) path[i] = way[n - 1 - i];
        Board b = p->start;
        int from = 0;                                          /* пропускаємо правильний початок */
        while (from < n && p->nodes[path[from]].good) advance(&b, &p->nodes[path[from++]]);
        if (stray == GO_NONE && from < n) {
            char m[8];
            point_name(p->start.size, p->nodes[path[from]].move, m);
            snprintf(title, sizeof title, "Ваш хід %s: чому не вийшло", m);
            sequence(&k, &b, from + 1, path + from, extend(p, path, n) - from, title, NULL);
        } else if (stray != GO_NONE) {
            Page *g = new_page(&k, &b, from + 1);
            char m[8], fact[300];
            point_name(p->start.size, stray, m);
            snprintf(g->title, sizeof g->title, "Ваш хід %s", m);
            explain_move(&b, stray, me, fact, sizeof fact);
            add(g->text, sizeof g->text, fact[0] ? "%d. %s %s: %s.\n" : "%d. %s %s.\n", from + 1, Who(me), m, fact);
            put(g, stray, me);
            add(g->text, sizeof g->text, "Автор задачі цей хід не розбирає.");
            if (!from && hits) add(g->text, sizeof g->text, " Ключова точка тут %s: якщо її пропустити, туди підуть %s.", at, who(foe));
            add(g->text, sizeof g->text, " Розв'язок на наступній сторінці.");
        }
    }

    /* 2. розв'язок */
    if (wrong && hits) snprintf(intro, sizeof intro, hits == wrong && wrong > 1 ?
        "Ключова точка %s: на кожен інший хід %s відповідають саме сюди." :
        "Ключова точка %s: якщо її пропустити, туди підуть %s.", at, who(foe));
    int solution[EX_MOVES + 1], len;
    solution[0] = best;
    len = extend(p, solution, 1);
    sequence(&k, &p->start, 1, solution, len, "Розв'язок", intro[0] ? intro : NULL);

    /* 3. інші перші ходи: спершу теж правильні, тоді хибні */
    for (int good = 1; good >= 0; good--)
        for (int c = p->nodes[0].child; c; c = p->nodes[c].next) {
            if (c == best || p->nodes[c].good != good || p->nodes[c].move == key) continue;
            if (failed && k.count && !good) {                  /* помилку гравця вже показано */
                int i = failed, up;
                while ((up = parent_of(p, i))) i = up;
                if (i == c) continue;
            }
            char m[8];
            point_name(p->start.size, p->nodes[c].move, m);
            snprintf(title, sizeof title, good ? "Можна й %s" : "Чому не %s?", m);
            path[0] = c;
            sequence(&k, &p->start, 1, path, extend(p, path, 1), title, NULL);
        }

    /* 4. інші відповіді суперника і пізніші помилки вздовж розв'язку */
    Board b = p->start;
    for (int i = 0; i < len; i++) {
        advance(&b, &p->nodes[solution[i]]);
        int shown = 0;
        for (int c = p->nodes[solution[i]].child; c && shown < 4; c = p->nodes[c].next) {
            if (i + 1 < len && c == solution[i + 1]) continue;
            int mine = p->nodes[c].color == me;
            if (mine && p->nodes[c].good) continue;
            char m[8];
            point_name(p->start.size, p->nodes[c].move, m);
            if (mine) snprintf(title, sizeof title, "Хід %d: чому не %s?", i + 2, m);
            else snprintf(title, sizeof title, "А якщо %s підуть на %s?", who(foe), m);
            path[0] = c;
            sequence(&k, &b, i + 2, path, extend(p, path, 1), title, NULL);
            shown++;
        }
    }
    return k.count;
}
