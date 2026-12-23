/* Гра ґо для PocketBook: екрани та дотики. Ліцензія GPLv3 (через GNU Go). */
#include "engine.h"
#include "go.h"
#include "lessons.h"
#include "problems.h"
#include "explain.h"
#include "weak.h"
#include <dirent.h>
#include <inkview.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define INK   0x000000
#define PAPER 0xffffff
#define DARK  0x555555
#define MID   0x888888
#define SOFT  0xdddddd
#ifndef THINK_LIMIT
#define THINK_LIMIT 60          /* секунд на хід, далі швидкий режим */
#endif

enum { S_GAME, S_MENU, S_NEW, S_LESSONS, S_LESSON, S_PACKS, S_PROBLEM, S_GAMES, S_REVIEW, S_STATS, S_GRID, S_EXPLAIN };
enum { ASK_NOTHING, ASK_MOVE, ASK_HINT, ASK_DEAD, ASK_ESTIMATE };
enum {
    B_PASS = 1, B_UNDO, B_HINT, B_ESTIMATE, B_MENU, B_RESUME, B_FINISH, B_NEW, B_CONTINUE, B_LESSONS, B_SAVE,
    B_RESIGN, B_CONFIRM, B_ATARI, B_EXIT, B_START, B_PREV, B_NEXT, B_LIST, B_PACKS, B_GAMES, B_STATS,
    B_PAGE_BACK, B_PAGE_NEXT, B_RETRY, B_PHINT, B_PPREV, B_PNEXT, B_REVIEW, B_BACK10, B_BACK1, B_FWD1, B_FWD10,
    B_PLAY_HERE, B_EXPLAIN, B_GRID, B_EX_CLOSE, B_EX_BACK, B_EX_NEXT, B_CELLS_BACK, B_CELLS_NEXT,
    B_MODE = 100, B_SIZE = 200, B_COLOR = 300, B_LEVEL = 400, B_HANDICAP = 500, B_LESSON = 600, B_KOMI = 700,
    B_ENTRY = 800
};

typedef struct { int x, y, w, h, id; } Button;
typedef struct { int x, y, cell, size, left, top, cols, rows; } Grid;   /* x, y: лівий верхній видимий перетин */

static int W, H, screen = S_GAME, updates;
static ifont *f_small, *f_text, *f_bold, *f_big;
static Button buttons[200];
static int button_count;
static Grid grid;

static Game game, draft;                 /* draft: параметри на екрані «Нова гра» */
static int ghost = GO_NONE, asked, confirm_moves = 1, warn_atari = 1, lessons_done;
static time_t asked_at;
static int effort_now;
static int hints[3], hint_count, estimated;
static unsigned char dead[GO_POINTS], est[GO_POINTS];
static int have_dead;
static char status[256], notice[200];    /* рядок під дошкою і рядок у меню */
static int wins[20][11], losses[20][11]; /* [розмір][рівень] */

static Game record, view;                /* розбір: уся партія і позиція на ході view.count */
static char rtext[256];

#define PAGE 9
typedef struct { char path[300], title[120]; } Entry;
static Entry *entries;
static int entry_count, page;

static Collection pack;
static Problem prob;
static Board pboard;
static int pack_id, pindex, pnode, plast, phint, phinted, pstate, builtin;
static char ptext[512], pack_title[120], pack_key[40], *psolved;
enum { P_PLAY, P_SOLVED, P_FAILED, P_BROKEN };
static int pfailed, pstray = GO_NONE, asked_explain;     /* де помилка; чи вже попередили, що буде відповідь */
static Page *ex; static int ex_count, ex_at;
#define CELLS 140
static int cells_page;

static int lesson, step, solved;
static Board lboard;
static char ltext[512];

static int u(int v) { return v * W / 1404; }

/* ---- файли ---- */

static const char *path_of(const char *dir, const char *name)
{
    static char p[300];
    const char *base = getenv("GO_DATA_DIR");
    snprintf(p, sizeof p, "%s%s", base ? base : FLASHDIR, dir);
    iv_mkdir(p, 0777);
    size_t n = strlen(p);
    snprintf(p + n, sizeof p - n, "/%s", name);
    return p;
}

static void save_settings(void)
{
    FILE *f = fopen(path_of("/system/go-game", "settings.txt"), "w");
    if (!f) return;
    fprintf(f, "atari=%d\nkomi=%d\nconfirm=%d\nlessons=%d\nmode=%d\nsize=%d\nhuman=%d\nlevel=%d\nhandicap=%d\n",
            warn_atari, (int)(draft.komi * 2), confirm_moves, lessons_done, draft.mode, draft.size, draft.human, draft.level, draft.handicap);
    fclose(f);
}

static void load_settings(void)
{
    char key[32]; int v;
    game_init(&draft, 9, MODE_ENGINE, BLACK_STONE, 1, 0);
    FILE *f = fopen(path_of("/system/go-game", "settings.txt"), "r");
    if (!f) return;
    while (fscanf(f, " %31[a-z]=%d", key, &v) == 2) {
        if (!strcmp(key, "confirm")) confirm_moves = !!v;
        if (!strcmp(key, "atari")) warn_atari = !!v;
        if (!strcmp(key, "komi") && v >= 0 && v <= 30) draft.komi = v / 2.0;
        if (!strcmp(key, "lessons")) lessons_done = v;
        if (!strcmp(key, "mode")) draft.mode = v == MODE_TWO;
        if (!strcmp(key, "size") && (v == 9 || v == 13 || v == 19)) draft.size = v;
        if (!strcmp(key, "human") && (v == 1 || v == 2)) draft.human = v;
        if (!strcmp(key, "level") && v >= 1 && v <= 10) draft.level = v;
        if (!strcmp(key, "handicap") && v >= 2 && v <= max_handicap(draft.size)) draft.handicap = v;
    }
    fclose(f);
}

static void save_stats(void)
{
    FILE *f = fopen(path_of("/system/go-game", "stats.txt"), "w");
    if (!f) return;
    for (int s = 9; s < 20; s++) for (int l = 1; l < 11; l++)
        if (wins[s][l] || losses[s][l]) fprintf(f, "%d %d %d %d\n", s, l, wins[s][l], losses[s][l]);
    fclose(f);
}

static void load_stats(void)
{
    int s, l, w, n;
    FILE *f = fopen(path_of("/system/go-game", "stats.txt"), "r");
    if (!f) return;
    while (fscanf(f, "%d %d %d %d", &s, &l, &w, &n) == 4)
        if (s >= 9 && s < 20 && l > 0 && l < 11) { wins[s][l] = w; losses[s][l] = n; }
    fclose(f);
}

static void today(char *out, size_t n, const char *fmt)
{
    time_t t = time(NULL);
    strftime(out, n, fmt, localtime(&t));
}

static void autosave(void)
{
    char d[16]; today(d, sizeof d, "%Y-%m-%d");
    if (sgf_save(&game, path_of("/system/go-game", "autosave.sgf"), d))
        snprintf(status, sizeof status, "Не вдалося зберегти партію: перевірте вільне місце");
}

/* Папка Go у пам'яті рідера, видно через USB. Повертає ім'я файлу або NULL. */
static const char *export_game(void)
{
    static char name[64];
    char stamp[32], d[16];
    today(stamp, sizeof stamp, "%Y-%m-%d_%H%M");
    today(d, sizeof d, "%Y-%m-%d");
    snprintf(name, sizeof name, "%s.sgf", stamp);
    for (int i = 2; i < 100 && !access(path_of("/Go", name), F_OK); i++)
        snprintf(name, sizeof name, "%s_%d.sgf", stamp, i);
    return sgf_save(&game, path_of("/Go", name), d) ? NULL : name;
}

/* ---- малювання ---- */

static int blend(int fg, int bg, float a)
{
    int f = fg & 255, b = bg & 255, v = b + (int)((f - b) * a + (f > b ? 0.5f : -0.5f));
    return v << 16 | v << 8 | v;
}

static float root(float v)
{
    float r = v > 1 ? v : 1;
    for (int i = 0; i < 16; i++) r = 0.5f * (r + v / r);
    return r;
}

/* Круг зі згладженим краєм. */
static void disc(int cx, int cy, int r, int fg, int bg)
{
    for (int dy = -r; dy <= r; dy++) {
        float half = root((float)(r * r - dy * dy) + 0.25f);
        int in = (int)half - 1;
        if (in >= 0) FillArea(cx - in, cy + dy, 2 * in + 1, 1, fg);
        for (int dx = in < 0 ? 0 : in + 1; dx <= r + 1; dx++) {
            float a = r + 0.5f - root((float)(dx * dx + dy * dy));
            if (a <= 0) break;
            int c = a >= 1 ? fg : blend(fg, bg, a);
            DrawPixel(cx + dx, cy + dy, c);
            if (dx) DrawPixel(cx - dx, cy + dy, c);
        }
    }
}

static void stone(int x, int y, int r, int color)
{
    disc(x, y, r, INK, PAPER);
    if (color == WHITE_STONE) disc(x, y, r - (r > 24 ? 3 : 2), PAPER, INK);
}

static void text(int x, int y, int w, int h, const char *s, ifont *f, int color, int flags)
{
    SetFont(f, color);
    DrawTextRect(x, y, w, h, s, flags);
}

static void button(int x, int y, int w, int h, const char *s, int id, int on)
{
    FillArea(x, y, w, h, INK);
    if (!on) FillArea(x + 3, y + 3, w - 6, h - 6, PAPER);
    text(x + 6, y, w - 12, h, s, f_text, on ? PAPER : INK, ALIGN_CENTER | VALIGN_MIDDLE);
    if (button_count < (int)(sizeof buttons / sizeof *buttons))
        buttons[button_count++] = (Button){ x, y, w, h, id };
}

static void button_row(int y, int n, const char **names, const int *ids)
{
    int m = u(24), gap = u(16), w = (W - 2 * m - (n - 1) * gap) / n;
    for (int i = 0; i < n; i++) button(m + i * (w + gap), y, w, u(120), names[i], ids[i], 0);
}

static int gx(int p) { return grid.x + (p % grid.size - grid.left) * grid.cell; }
static int gy(int p) { return grid.y + (p / grid.size - grid.top) * grid.cell; }

/* Частина дошки від (l, t) до (r, d) включно, вписана в прямокутник. */
static void draw_part(const Board *b, int x, int y, int w, int h, int l, int t, int r, int d)
{
    int n = b->size, cols = r - l + 1, rows = d - t + 1;
    int cell = w / (cols + 1) < h / (rows + 1) ? w / (cols + 1) : h / (rows + 1);
    if (cell > u(150)) cell = u(150);
    int lw = (cols - 1) * cell, lh = (rows - 1) * cell;
    grid = (Grid){ x + (w - lw) / 2, y + (h - lh) / 2, cell, n, l, t, cols, rows };
    int half = cell / 2, x0 = grid.x - (l ? half : 1), x1 = grid.x + lw + (r < n - 1 ? half : 1);
    int y0 = grid.y - (t ? half : 1), y1 = grid.y + lh + (d < n - 1 ? half : 1);
    int o = cell * 47 / 100 + u(28), k = u(56);             /* підписи одразу за крайнім каменем */
    char s[12];
    for (int i = 0; i < rows; i++) {
        int e = i + t == 0 || i + t == n - 1 ? 4 : 2;
        FillArea(x0, grid.y + i * cell - e / 2, x1 - x0, e, INK);
        snprintf(s, sizeof s, "%d", n - i - t);
        text(grid.x - o - k / 2, grid.y + i * cell - k / 2, k, k, s, f_small, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
    }
    for (int i = 0; i < cols; i++) {
        int c = i + l, e = c == 0 || c == n - 1 ? 4 : 2;
        FillArea(grid.x + i * cell - e / 2, y0, e, y1 - y0, INK);
        s[0] = 'A' + c + (c >= 8); s[1] = 0;
        text(grid.x + i * cell - k / 2, grid.y + lh + o - k / 2, k, k, s, f_small, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
    }
    int lo = n >= 13 ? 3 : 2, stars[3] = { lo, n / 2, n - 1 - lo };
    for (int i = 0; i < 9; i++) {
        int c = stars[i % 3], q = stars[i / 3];
        if ((n < 13 && i % 2) || c < l || c > r || q < t || q > d) continue;
        disc(grid.x + (c - l) * cell, grid.y + (q - t) * cell, u(n == 19 ? 7 : 9), INK, PAPER);
    }
    for (int q = t; q <= d; q++) for (int c = l; c <= r; c++)
        if (b->at[q * n + c]) stone(gx(q * n + c), gy(q * n + c), cell * 47 / 100, b->at[q * n + c]);
}

static void draw_board(const Board *b, int left, int top, int side)
{
    draw_part(b, left, top, side, side, 0, 0, b->size - 1, b->size - 1);
}

/* Квадратик на точці: своя територія, підказка, останній хід. */
static void mark(int p, int half, int color, int hollow)
{
    int x = gx(p), y = gy(p);
    FillArea(x - half, y - half, 2 * half, 2 * half, color);
    if (hollow) FillArea(x - half + 5, y - half + 5, 2 * half - 10, 2 * half - 10, PAPER);
}

static void mark_owner(int p, int color)
{
    int k = grid.cell / 7;
    mark(p, k + 3, color == WHITE_STONE ? INK : PAPER, 0);
    mark(p, k, color == WHITE_STONE ? PAPER : INK, 0);
}

static void mark_last(const Board *b, int p)
{
    if (p < 0) return;
    int black = b->at[p] == BLACK_STONE;
    disc(gx(p), gy(p), grid.cell / 7, black ? PAPER : INK, black ? INK : PAPER);
}

static void mark_hints(void)
{
    for (int i = 0; i < hint_count; i++) {
        char s[2] = { '1' + i, 0 };
        int k = grid.cell / 3 > u(24) ? grid.cell / 3 : u(24);
        if (k > u(38)) k = u(38);
        mark(hints[i], k, INK, 1);
        text(gx(hints[i]) - k, gy(hints[i]) - k, 2 * k, 2 * k, s, f_small, INK, ALIGN_CENTER | VALIGN_MIDDLE);
    }
}

static void mark_estimate(int size)
{
    if (estimated) for (int p = 0; p < size * size; p++) if (est[p]) mark_owner(p, est[p]);
}

static void draw_side(const Game *g, int y, int color)
{
    char s[120];
    int active = !g->result[0] && !game_over(g) && g->board.turn == color;
    if (active) FillArea(0, y, u(14), u(100), INK);
    stone(u(80), y + u(50), u(36), color);
    if (g->mode == MODE_TWO) snprintf(s, sizeof s, "%s", g->name[color][0] ? g->name[color] : color == BLACK_STONE ? "Чорні" : "Білі");
    else if (color == g->human) snprintf(s, sizeof s, "Ви");
    else snprintf(s, sizeof s, "GNU Go, рівень %d", g->level);
    text(u(150), y, u(640), u(100), s, active ? f_bold : f_text, INK, ALIGN_LEFT | VALIGN_MIDDLE);
    snprintf(s, sizeof s, "Полонених: %d", g->board.captures[color]);
    text(u(800), y, u(340), u(100), s, f_text, INK, ALIGN_LEFT | VALIGN_MIDDLE);
}

static void number(char *out, size_t n, double v)
{
    snprintf(out, n, v == (int)v ? "%.0f" : "%.1f", v);
    for (char *c = out; *c; c++) if (*c == '.') *c = ',';
}

static void result_text(const char *r, char *out, size_t n)
{
    const char *who = r[0] == 'B' ? "Чорні" : "Білі";
    if (!strcmp(r, "0") || !strncasecmp(r, "draw", 4)) snprintf(out, n, "Нічия");
    else if ((r[0] != 'B' && r[0] != 'W') || r[1] != '+') snprintf(out, n, "Результат: %s", r);
    else if (r[2] == 'R') snprintf(out, n, "%s виграли: суперник здався", who);
    else if (r[2] == 'T') snprintf(out, n, "%s виграли за часом", who);
    else if (r[2] >= '0' && r[2] <= '9') {
        char v[16]; number(v, sizeof v, atof(r + 2));
        snprintf(out, n, "%s виграли на %s", who, v);
    } else snprintf(out, n, "%s виграли", who);
}

static void draw_head(const Game *g, const char *corner)
{
    draw_side(g, u(10), BLACK_STONE);
    draw_side(g, u(115), WHITE_STONE);
    text(u(1140), u(10), u(240), u(100), corner, f_text, INK, ALIGN_RIGHT | VALIGN_MIDDLE);
    FillArea(0, u(224), W, 2, INK);
}

static void draw_game(void)
{
    char s[256];
    int scoring = game_over(&game) && !game.result[0], over = game.result[0] != 0;
    snprintf(s, sizeof s, "Хід %d", game.count);
    draw_head(&game, s);

    int bottom = H - u(144), line = u(110), top = u(230);
    int side = bottom - line - top < W ? bottom - line - top : W;
    int left = (W - side) / 2;
    draw_board(&game.board, left, top, side);
    int cell = grid.cell, last = game_last(&game);

    if (have_dead && (scoring || over)) {
        Score sc;
        score_count(&game.board, dead, game.komi, &sc);
        for (int p = 0; p < game.size * game.size; p++) {
            if (sc.owner[p]) mark_owner(p, sc.owner[p]);
        }
        if (scoring) {
            char b[16], w[16];
            number(b, sizeof b, sc.total[1]); number(w, sizeof w, sc.total[2]);
            snprintf(status, sizeof status, "Чорні %s : %s Білі. Торкніться мертвих груп", b, w);
        }
    } else mark_last(&game.board, last);
    mark_estimate(game.size);
    mark_hints();
    if (ghost >= 0) {
        int x = gx(ghost), y = gy(ghost), r = cell * 47 / 100;
        disc(x, y, r, MID, PAPER);
        if (game.board.turn == WHITE_STONE) disc(x, y, r - u(9), PAPER, MID);
    }
    if (over) result_text(game.result, status, sizeof status);
    text(u(24), bottom - line, W - u(48), line, status, over ? f_bold : f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE);

    if (scoring) {
        const char *n[] = { "Грати далі", "Готово", "Меню" };
        int id[] = { B_RESUME, B_FINISH, B_MENU };
        button_row(bottom, 3, n, id);
    } else if (over) {
        const char *n[] = { "Нова гра", "Назад", "Розбір", "Меню" };
        int id[] = { B_NEW, B_UNDO, B_REVIEW, B_MENU };
        button_row(bottom, 4, n, id);
    } else {
        const char *n[] = { "Пас", "Назад", "Підказка", "Оцінка", "Меню" };
        int id[] = { B_PASS, B_UNDO, B_HINT, B_ESTIMATE, B_MENU };
        button_row(bottom, 5, n, id);
    }
}

static void title(const char *s)
{
    text(u(60), u(20), W - u(120), u(120), s, f_big, INK, ALIGN_LEFT | VALIGN_MIDDLE);
    FillArea(0, u(150), W, 2, INK);
}

static void draw_menu(void)
{
    title("Ґо");
    int over = game.result[0] || game_over(&game), y = u(200), w = (W - u(224)) / 2, x2 = u(124) + w;
    static const struct { const char *name; int id; } m[] = {
        { "До гри", B_CONTINUE }, { "Нова гра", B_NEW }, { "Уроки", B_LESSONS }, { "Задачі", B_PACKS },
        { "Мої партії", B_GAMES }, { "Статистика", B_STATS }, { "Зберегти партію", B_SAVE }, { "Здатися", B_RESIGN },
    };
    for (int i = 0; i < 8; i++) {
        if (m[i].id == B_RESIGN && over) continue;
        button(i % 2 ? x2 : u(100), y + i / 2 * u(165), w, u(140), m[i].name, m[i].id, 0);
    }
    y += 4 * u(165) + u(40);
    button(u(100), y, W - u(200), u(120), confirm_moves ? "Підтверджувати хід другим дотиком: так" :
           "Підтверджувати хід другим дотиком: ні", B_CONFIRM, 0);
    button(u(100), y + u(145), W - u(200), u(120), warn_atari ? "Попереджати про атарі: так" : "Попереджати про атарі: ні", B_ATARI, 0);
    button(u(100), y + u(330), W - u(200), u(140), "Вихід", B_EXIT, 0);
    text(u(60), y + u(490), W - u(120), u(150), notice, f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE);
    text(u(60), H - u(170), W - u(120), u(150),
         "Рушій: GNU Go 3.8, Free Software Foundation. Вбудовані задачі: ko-toolbox/tsumego"
#ifdef WITH_GGG
         ", Go Game Guru (CC BY-NC-SA 4.0), лише для себе"
#endif
         ". "
         "Вільна програма, ліцензія GPLv3, без жодних гарантій.",
         f_small, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
}

static int choices(int y, const char *label, int n, const char **names, int base, const int *vals, int cur)
{
    text(u(60), y, W - u(120), u(70), label, f_bold, INK, ALIGN_LEFT | VALIGN_MIDDLE);
    int gap = u(14), w = (W - u(120) - (n - 1) * gap) / n;
    for (int i = 0; i < n; i++)
        button(u(60) + i * (w + gap), y + u(76), w, u(110), names[i], base + vals[i], vals[i] == cur);
    return y + u(230);
}

static void draw_new(void)
{
    title("Нова гра");
    int y = u(180);
    const char *m[] = { "Комп'ютер", "Удвох" }; int mv[] = { MODE_ENGINE, MODE_TWO };
    y = choices(y, "Суперник", 2, m, B_MODE, mv, draft.mode);
    const char *s[] = { "9×9", "13×13", "19×19" }; int sv[] = { 9, 13, 19 };
    y = choices(y, "Дошка", 3, s, B_SIZE, sv, draft.size);
    if (draft.mode == MODE_ENGINE) {
        const char *c[] = { "Чорні", "Білі" }; int cv[] = { BLACK_STONE, WHITE_STONE };
        y = choices(y, "Ви граєте", 2, c, B_COLOR, cv, draft.human);
        const char *l[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10" };
        int lv[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
        y = choices(y, "Рівень: 1 найлегший, 10 найсильніший", 10, l, B_LEVEL, lv, draft.level);
    }
    const char *h[] = { "Без", "2", "3", "4", "5", "6", "7", "8", "9" };
    int hv[] = { 0, 2, 3, 4, 5, 6, 7, 8, 9 };
    y = choices(y, "Фора для чорних", max_handicap(draft.size), h, B_HANDICAP, hv, draft.handicap);
    const char *k[] = { "0,5", "5,5", "6,5", "7,5" }; int kv[] = { 1, 11, 13, 15 };
    y = choices(y, "Комі для білих", 4, k, B_KOMI, kv, (int)(draft.komi * 2));
    if (draft.mode == MODE_ENGINE && draft.size == 19 && draft.level >= 9)
        text(u(60), y, W - u(120), u(110), "На 19×19 на рівнях 9 і 10 комп'ютер може думати довго.", f_text, DARK, ALIGN_LEFT | VALIGN_MIDDLE);
    const char *n[] = { "Скасувати", "Почати" }; int id[] = { B_CONTINUE, B_START };
    button_row(H - u(144), 2, n, id);
}

static void draw_lessons(void)
{
    title("Уроки");
    int y = u(180);
    for (int i = 0; i < lesson_count; i++) {
        char s[160];
        snprintf(s, sizeof s, "%d. %s%s", i + 1, lessons[i].title, lessons_done >> i & 1 ? "  (пройдено)" : "");
        button(u(60), y, W - u(120), u(126), s, B_LESSON + i, 0);
        y += u(146);
    }
    const char *n[] = { "До гри", "Меню" }; int id[] = { B_CONTINUE, B_MENU };
    button_row(H - u(144), 2, n, id);
}

static void draw_lesson(void)
{
    const Step *st = &lessons[lesson].steps[step];
    char s[160];
    snprintf(s, sizeof s, "%s  %d/%d", lessons[lesson].title, step + 1, lessons[lesson].count);
    title(s);
    int side = u(1080), top = u(165);
    draw_board(&lboard, (W - side) / 2, top, side);
    if (!solved) for (int p = 0; p < 81; p++)
        if (st->rows[p / 9][p % 9] == 'o') mark(p, grid.cell / 6, INK, 1);
    int y = top + side + u(5);
    text(u(60), y, W - u(120), H - u(154) - y, ltext, f_text, INK, ALIGN_LEFT | VALIGN_TOP);
    const char *n[] = { "До списку", "Попередній", !st->answer || solved ? "Далі" : "Пропустити" };
    int id[] = { B_LIST, B_PREV, B_NEXT };
    button_row(H - u(144), 3, n, id);
}

static int page_count(void) { return entry_count ? (entry_count + PAGE - 1) / PAGE : 1; }

static void draw_entries(const char *name, const char *empty)
{
    char s[160];
    if (page_count() > 1) snprintf(s, sizeof s, "%s  %d/%d", name, page + 1, page_count());
    else snprintf(s, sizeof s, "%s", name);
    title(s);
    int y = u(180);
    for (int i = page * PAGE; i < entry_count && i < (page + 1) * PAGE; i++, y += u(146))
        button(u(60), y, W - u(120), u(126), entries[i].title, B_ENTRY + i, 0);
    if (!entry_count) text(u(60), y, W - u(120), u(300), empty, f_text, INK, ALIGN_LEFT | VALIGN_TOP);
    if (screen == S_PACKS) text(u(60), H - u(260), W - u(120), u(110),
        "Щоб додати збірку, скопіюйте файли SGF у папку Go/problems на рідері.", f_small, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
    if (page_count() > 1) {
        const char *n[] = { "Попередні", "Меню", "Наступні" }; int id[] = { B_PAGE_BACK, B_MENU, B_PAGE_NEXT };
        button_row(H - u(144), 3, n, id);
    } else { const char *n[] = { "Меню" }; int id[] = { B_MENU }; button_row(H - u(144), 1, n, id); }
}

static void draw_problem(void)
{
    char s[200];
    int done = 0;
    for (int i = 0; i < pack.count; i++) done += psolved[i] == '1';
    snprintf(s, sizeof s, "Задача %d/%d", pindex + 1, pack.count);
    text(u(60), u(10), u(760), u(100), s, f_big, INK, ALIGN_LEFT | VALIGN_MIDDLE);
    snprintf(s, sizeof s, "Розв'язано: %d", done);
    text(u(830), u(10), u(520), u(100), s, f_text, INK, ALIGN_RIGHT | VALIGN_MIDDLE);
    text(u(60), u(105), u(760), u(60), pack_title, f_small, DARK, ALIGN_LEFT | VALIGN_MIDDLE);
    if (psolved[pindex] != '0') text(u(830), u(105), u(520), u(60), psolved[pindex] == '1' ? "Цю вже розв'язано" : "Цю пройдено з підказкою",
                                     f_small, INK, ALIGN_RIGHT | VALIGN_MIDDLE);
    FillArea(0, u(172), W, 2, INK);
    int bottom = H - u(280), line = u(200), top = u(180);
    if (pstate != P_BROKEN) {
        draw_part(&pboard, u(30), top, W - u(30), bottom - line - top, prob.left, prob.top, prob.right, prob.bottom);
        if (plast >= 0 && pboard.at[plast]) mark_last(&pboard, plast);
        if (phint >= 0) mark(phint, grid.cell / 5, INK, 1);
    }
    text(u(40), bottom - line, W - u(80), line, ptext, strlen(ptext) > 230 ? f_small : pstate == P_SOLVED ? f_bold : f_text,
         INK, ALIGN_CENTER | VALIGN_MIDDLE);
    const char *a[] = { "Підказка", "Пояснення", "Заново" }; int ai[] = { B_PHINT, B_EXPLAIN, B_RETRY };
    button_row(bottom, 3, a, ai);
    const char *b[] = { "Усі задачі", "Назад", "Далі" }; int bi[] = { B_GRID, B_PPREV, B_PNEXT };
    button_row(H - u(144), 3, b, bi);
}

static void draw_grid(void)
{
    char s[160];
    int pages = (pack.count + CELLS - 1) / CELLS, w = (W - u(100)) / 10, h = u(102);
    title(pack_title);
    for (int i = cells_page * CELLS, k = 0; i < pack.count && k < CELLS; i++, k++) {
        int x = u(50) + k % 10 * w, y = u(165) + k / 10 * h, bw = w - u(10), bh = h - u(10);
        int full = psolved[i] == '1', half = psolved[i] == '2';
        FillArea(x, y, bw, bh, INK);
        if (!full) { int e = i == pindex ? u(8) : 2; FillArea(x + e, y + e, bw - 2 * e, bh - 2 * e, half ? SOFT : PAPER); }
        snprintf(s, sizeof s, "%d", i + 1);
        text(x, y, bw, bh, s, i == pindex ? f_bold : f_text, full ? PAPER : INK, ALIGN_CENTER | VALIGN_MIDDLE);
        if (button_count < (int)(sizeof buttons / sizeof *buttons)) buttons[button_count++] = (Button){ x, y, bw, bh, B_ENTRY + i };
    }
    text(u(40), H - u(255), W - u(80), u(100), "Чорні клітинки: розв'язано. Сірі: з підказкою або поясненням, варто повторити.",
         f_small, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
    if (pages > 1) {
        const char *n[] = { "До збірок", "Попередні", "Наступні" }; int id[] = { B_PACKS, B_CELLS_BACK, B_CELLS_NEXT };
        button_row(H - u(144), 3, n, id);
    } else { const char *n[] = { "До збірок", "Меню" }; int id[] = { B_PACKS, B_MENU }; button_row(H - u(144), 2, n, id); }
}

/* Діаграма, як у книжках: ходи пронумеровано, захоплені камені лишаються на місці. */
static void draw_explain(void)
{
    char s[40];
    const Page *g = &ex[ex_at];
    text(u(60), u(10), u(1060), u(100), g->title, f_bold, INK, ALIGN_LEFT | VALIGN_MIDDLE);
    snprintf(s, sizeof s, "%d/%d", ex_at + 1, ex_count);
    text(u(1130), u(10), u(220), u(100), s, f_text, INK, ALIGN_RIGHT | VALIGN_MIDDLE);
    FillArea(0, u(118), W, 2, INK);
    int bottom = H - u(144), words = u(640), top = u(125);
    draw_part(&g->base, u(30), top, W - u(30), bottom - words - top, prob.left, prob.top, prob.right, prob.bottom);
    for (int i = g->count - 1; i >= 0; i--) {              /* перший хід у точку малюємо останнім */
        int p = g->move[i], k = grid.cell / 2;
        if (p < 0) continue;
        stone(gx(p), gy(p), grid.cell * 47 / 100, g->color[i]);
        snprintf(s, sizeof s, "%d", g->first + i);
        text(gx(p) - k, gy(p) - k, 2 * k, 2 * k, s, grid.cell >= u(80) ? f_text : f_small, g->color[i] == BLACK_STONE ? PAPER : INK,
             ALIGN_CENTER | VALIGN_MIDDLE);
    }
    text(u(60), bottom - words + u(10), W - u(120), words - u(30), g->text, explain_rows(g->text, 42) <= 10 ? f_text : f_small, INK, ALIGN_LEFT | VALIGN_TOP);
    const char *n[] = { "До задачі", "Назад", "Далі" }; int id[] = { B_EX_CLOSE, B_EX_BACK, B_EX_NEXT };
    button_row(bottom, 3, n, id);
}

static void draw_review(void)
{
    char s[64];
    snprintf(s, sizeof s, "%d з %d", view.count, record.count);
    draw_head(&view, s);
    int bottom = H - u(280), line = u(90), top = u(230), side = bottom - line - top;
    if (side > W) side = W;
    draw_board(&view.board, (W - side) / 2, top, side);
    mark_last(&view.board, game_last(&view));
    mark_estimate(view.size);
    mark_hints();
    text(u(24), bottom - line, W - u(48), line, rtext, f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE);
    const char *a[] = { "10 назад", "Хід назад", "Хід вперед", "10 вперед" }; int ai[] = { B_BACK10, B_BACK1, B_FWD1, B_FWD10 };
    button_row(bottom, 4, a, ai);
    const char *b[] = { "Підказка", "Оцінка", "Грати звідси", "До списку" }; int bi[] = { B_HINT, B_ESTIMATE, B_PLAY_HERE, B_GAMES };
    button_row(H - u(144), 4, b, bi);
}

static void draw_stats(void)
{
    char s[80];
    static const int sizes[] = { 9, 13, 19 };
    title("Статистика: перемоги і поразки");
    int y = u(180), row = u(105), col = (W - u(120)) / 4;
    const char *head[] = { "Рівень", "9×9", "13×13", "19×19" };
    for (int c = 0; c < 4; c++) text(u(60) + c * col, y, col, row, head[c], f_bold, INK, ALIGN_CENTER | VALIGN_MIDDLE);
    int tw[3] = { 0 }, tl[3] = { 0 };
    for (int l = 1; l <= 11; l++) {
        y += row;
        FillArea(u(60), y, W - u(120), 2, l == 11 ? INK : SOFT);
        if (l < 11) snprintf(s, sizeof s, "%d", l); else snprintf(s, sizeof s, "Разом");
        text(u(60), y, col, row, s, l == 11 ? f_bold : f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE);
        for (int k = 0; k < 3; k++) {
            int w = l < 11 ? wins[sizes[k]][l] : tw[k], n = l < 11 ? losses[sizes[k]][l] : tl[k];
            if (l < 11) { tw[k] += w; tl[k] += n; }
            if (w + n) snprintf(s, sizeof s, "%d : %d", w, n); else snprintf(s, sizeof s, "–");
            text(u(60) + (k + 1) * col, y, col, row, s, l == 11 ? f_bold : f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE);
        }
    }
    text(u(60), y + row + u(20), W - u(120), u(140),
         "Коли впевнено виграєте, піднімайте рівень або зменшуйте фору.", f_text, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
    const char *n[] = { "Меню" }; int id[] = { B_MENU };
    button_row(H - u(144), 1, n, id);
}

static void redraw(int full)
{
    button_count = 0;
    ClearScreen();
    switch (screen) {
    case S_GAME: draw_game(); break;
    case S_MENU: draw_menu(); break;
    case S_NEW: draw_new(); break;
    case S_LESSONS: draw_lessons(); break;
    case S_LESSON: draw_lesson(); break;
    case S_PACKS: draw_entries("Задачі", ""); break;
    case S_PROBLEM: draw_problem(); break;
    case S_GAMES: draw_entries("Мої партії", "Тут з'являться завершені та збережені партії. Можна також скопіювати чужі файли SGF у папку Go на рідері."); break;
    case S_REVIEW: draw_review(); break;
    case S_STATS: draw_stats(); break;
    case S_GRID: draw_grid(); break;
    case S_EXPLAIN: draw_explain(); break;
    }
    if (full || ++updates >= 24) { updates = 0; FullUpdate(); }   /* прибирає сліди e-ink */
    else PartialUpdate(0, 0, W, H);
}

static void go_to(int s);

/* ---- перебіг партії ---- */

static void poll_engine(void);

static void clear_marks(void) { ghost = GO_NONE; hint_count = estimated = 0; }

static int ask(int what, const Game *g, int effort, const char *cmd)
{
    clear_marks();
    if (engine_ask(g, effort, cmd)) {
        asked = ASK_NOTHING;
        snprintf(g == &view ? rtext : status, sizeof status, "Комп'ютерний суперник не запустився");
        return -1;
    }
    asked = what;
    asked_at = time(NULL);
    effort_now = effort;
    iv_sleepmode(0);
    SetWeakTimer("go-engine", poll_engine, 100);
    return 0;
}

static void cancel_engine(void)
{
    if (!asked) return;
    engine_stop();
    ClearTimer(poll_engine);
    iv_sleepmode(1);
    asked = ASK_NOTHING;
}

static int engine_turn(void) { return game.mode == MODE_ENGINE && game.board.turn != game.human; }

/* Після кожної зміни партії: зберегти й вирішити, що далі. */
static void next_turn(const char *prefix)
{
    clear_marks();
    have_dead = 0;
    status[0] = 0;
    if (game.result[0]) { autosave(); return; }
    if (game_over(&game)) {
        snprintf(status, sizeof status, "Гру завершено, рахую…");
        memset(dead, 0, sizeof dead);
        autosave();
        if (ask(ASK_DEAD, &game, 5, "final_status_list dead")) have_dead = 1;
        return;
    }
    if (engine_turn()) {
        snprintf(status, sizeof status, "Комп'ютер думає…");
        autosave();
        ask(ASK_MOVE, &game, engine_effort(game.level), game.board.turn == BLACK_STONE ? "genmove b" : "genmove w");
        return;
    }
    if (game.mode == MODE_ENGINE && game_last(&game) == GO_PASS) prefix = "Комп'ютер спасував. ";
    char warn[64] = "", at[8];
    int p = warn_atari ? board_atari(&game.board, game.board.turn) : GO_NONE;
    if (p >= 0) { point_name(game.size, p, at); snprintf(warn, sizeof warn, "Атарі на %s! ", at); }
    snprintf(status, sizeof status, "%s%s%s", prefix, warn,
             game.mode == MODE_ENGINE ? "Ваш хід" : game.board.turn == BLACK_STONE ? "Ходять чорні" : "Ходять білі");
    autosave();
}

/* Викликається при відкритті екрана гри: якщо рушій зупинили, він продовжує. */
static void wake_game(void)
{
    if (!asked && !game.result[0] && !(game_over(&game) && have_dead)) next_turn("");
}

static void go_to(int s)
{
    if (screen == S_REVIEW && s != S_REVIEW && asked) cancel_engine();
    if (screen == S_REVIEW || s == S_REVIEW) clear_marks();
    screen = s;
    if (s == S_GAME) wake_game();
    redraw(1);
}

static void finish(const char *result)
{
    snprintf(game.result, sizeof game.result, "%s", result);
    if (game.mode == MODE_ENGINE && !game.counted && game.count > 1 && (result[0] == 'B' || result[0] == 'W')) {
        int won = (result[0] == 'B') == (game.human == BLACK_STONE);
        (won ? wins : losses)[game.size][game.level]++;
        game.counted = 1;
        save_stats();
    }
    autosave();
    export_game();
}

static void show_hints(char *r, const Game *g, char *out, size_t n)
{
    char *list = strchr(r, '|'), *save;
    if (list) *list++ = 0;
    int best = point_parse(g->size, r);
    hint_count = 0;
    if (best < 0) {
        snprintf(out, n, best == GO_PASS ? "Підказка: можна пасувати" : "Підказка: становище дуже важке");
        return;
    }
    hints[hint_count++] = best;
    double top = 0;
    for (char *t = list ? strtok_r(list, " \n", &save) : NULL; t && hint_count < 3; t = strtok_r(NULL, " \n", &save)) {
        char *v = strtok_r(NULL, " \n", &save);
        int p = point_parse(g->size, t);
        double value = v ? atof(v) : 0;
        if (value > top) top = value;
        if (p >= 0 && p != best && value >= top * 0.6) hints[hint_count++] = p;
    }
    int k = snprintf(out, n, "Підказка: ");
    for (int i = 0; i < hint_count; i++) {
        char s[8]; point_name(g->size, hints[i], s);
        k += snprintf(out + k, n - k, "%s%s", i ? " або " : "", s);
    }
}

static void show_estimate(char *r, const Game *g, char *out, size_t n)
{
    char *m = strchr(r, '|'), v[16];
    double d = strlen(r) > 2 ? atof(r + 2) : 0;
    number(v, sizeof v, d);
    if (d < 0.05) snprintf(out, n, "Приблизна оцінка: порівну");
    else snprintf(out, n, "Приблизна оцінка: %s попереду на %s", r[0] == 'B' ? "чорні" : "білі", v);
    memset(est, 0, sizeof est);
    /* дві таблиці, з погляду чорних і з погляду білих: беремо суму */
    static double sum[GO_POINTS];
    memset(sum, 0, sizeof sum);
    for (int k = 0; k < 2 && m; k++, m = strchr(m, '|')) {
        m++;
        for (int p = 0; p < g->size * g->size; p++) sum[p] += strtod(m, &m);
    }
    for (int p = 0; p < g->size * g->size; p++) {
        est[p] = sum[p] > 0.8 ? WHITE_STONE : sum[p] < -0.8 ? BLACK_STONE : EMPTY;
        if (est[p] == g->board.at[p]) est[p] = EMPTY;
    }
    estimated = 1;
}

static void poll_engine(void)
{
    static char r[ENGINE_REPLY];
    int s = engine_poll(r, sizeof r), what = asked;
    if (s == ENGINE_WAIT) {
        /* процесор рідера повільний: якщо хід затягнувся, беремо швидший режим */
        if (what == ASK_MOVE && effort_now > 1 && time(NULL) - asked_at > THINK_LIMIT) {
            engine_stop();
            ask(ASK_MOVE, &game, 1, game.board.turn == BLACK_STONE ? "genmove b" : "genmove w");
        } else SetWeakTimer("go-engine", poll_engine, 100);
        return;
    }
    int on_review = screen == S_REVIEW;
    const Game *g = on_review ? &view : &game;
    char *out = on_review ? rtext : status;
    asked = ASK_NOTHING;
    iv_sleepmode(1);
    if (s != ENGINE_DONE) {
        if (what == ASK_DEAD) have_dead = 1;
        snprintf(out, sizeof status, "Комп'ютер не відповів. Спробуйте ще раз");
    } else if (what == ASK_MOVE) {
        if (!strncasecmp(r, "resign", 6)) {
            finish(game.board.turn == BLACK_STONE ? "W+R" : "B+R");
        } else {
            int p = weaken(&game.board, point_parse(game.size, r), game.level);
            if (p == GO_NONE || game_play(&game, p) < 0)
                snprintf(status, sizeof status, "Комп'ютер відповів незрозуміло: %.20s", r);
            else next_turn(p == GO_PASS ? "Комп'ютер спасував. " : "");
        }
    } else if (what == ASK_HINT) show_hints(r, g, out, sizeof status);
    else if (what == ASK_ESTIMATE) show_estimate(r, g, out, sizeof status);
    else if (what == ASK_DEAD) {
        for (char *t = strtok(r, " \n"); t; t = strtok(NULL, " \n")) {
            int p = point_parse(game.size, t);
            if (p >= 0) dead[p] = 1;
        }
        have_dead = 1;
    }
    if (screen == S_GAME || on_review) redraw(what == ASK_DEAD);
}

static void ask_hint(const Game *g, char *out)
{
    snprintf(out, sizeof status, "Шукаю підказку…");
    ask(ASK_HINT, g, 5, g->board.turn == BLACK_STONE ? "reg_genmove b;top_moves" : "reg_genmove w;top_moves");
}

static void ask_estimate(const Game *g, char *out)
{
    snprintf(out, sizeof status, "Оцінюю позицію…");
    ask(ASK_ESTIMATE, g, 1, "estimate_score;initial_influence black territory_value;initial_influence white territory_value");
}

static void undo(void)
{
    cancel_engine();
    int n = game.count;
    if (game.result[0] && game.result[2] == 'R') {          /* скасувати здачу */
        game.result[0] = 0;
        if (!engine_turn()) { next_turn(""); return; }
    }
    if (game.mode == MODE_TWO) n--;
    else {
        int first = game.start.turn;
        int lead = first == game.human ? 0 : 1;             /* парність ходів людини */
        do n--; while (n >= 0 && n % 2 != lead);
        if (n < 0) n = game.count;                          /* людина ще не ходила */
    }
    game_truncate(&game, n);
    next_turn("");
}

static void resume_play(void)
{
    cancel_engine();
    int n = game.count;
    while (n > 0 && game.moves[n - 1] == GO_PASS) n--;
    game_truncate(&game, n);
    if (engine_turn()) game_play(&game, GO_PASS);           /* хід лишається за людиною */
    next_turn("");
}

static void human_move(int p)
{
    if (game_play(&game, p) < 0) {
        snprintf(status, sizeof status, p == game.board.ko ? "Ко: спершу зіграйте деінде" :
                 "Сюди не можна: камінь не матиме дихання");
        ghost = GO_NONE;
    } else next_turn("");
}

static int point_at(int x, int y)
{
    int c = x - grid.x + grid.cell / 2, r = y - grid.y + grid.cell / 2;
    if (c < 0 || r < 0) return GO_NONE;
    c /= grid.cell; r /= grid.cell;
    return c < grid.cols && r < grid.rows ? (r + grid.top) * grid.size + c + grid.left : GO_NONE;
}

static void tap_game(int x, int y)
{
    int p = point_at(x, y);
    if (p < 0 || asked || game.result[0]) return;
    if (game_over(&game)) {
        if (!have_dead || !game.board.at[p]) return;
        int chain[GO_POINTS], n = board_chain(&game.board, p, chain, NULL), v = !dead[p];
        for (int i = 0; i < n; i++) dead[chain[i]] = v;
        redraw(0);
        return;
    }
    if (engine_turn() || game.board.at[p]) return;
    if (confirm_moves && p != ghost && board_legal(&game.board, p)) {
        char s[8]; point_name(game.size, p, s);
        clear_marks(); ghost = p;
        snprintf(status, sizeof status, "Торкніться %s ще раз, щоб поставити камінь", s);
    } else human_move(p);
    redraw(0);
}

/* ---- уроки ---- */

static void open_step(void)
{
    const Step *st = &lessons[lesson].steps[step];
    board_init(&lboard, 9);
    for (int p = 0; p < 81; p++) {
        char c = st->rows[p / 9][p % 9];
        lboard.at[p] = c == 'X' ? BLACK_STONE : c == 'O' ? WHITE_STONE : EMPTY;
    }
    solved = 0;
    snprintf(ltext, sizeof ltext, "%s", st->text);
    if (step == lessons[lesson].count - 1 && !st->answer) { lessons_done |= 1 << lesson; save_settings(); }
}

static void tap_lesson(int x, int y)
{
    const Step *st = &lessons[lesson].steps[step];
    int p = point_at(x, y);
    if (p < 0 || !st->answer || solved || lboard.at[p]) return;
    char name[8], list[64];
    point_name(9, p, name);
    snprintf(list, sizeof list, "%s", st->answer);
    int right = 0;
    for (char *a = strtok(list, " "); a; a = strtok(NULL, " ")) right |= !strcmp(a, name);
    if (right) {
        board_play(&lboard, p);
        solved = 1;
        snprintf(ltext, sizeof ltext, "%s", st->done);
        if (step == lessons[lesson].count - 1) { lessons_done |= 1 << lesson; save_settings(); }
    } else snprintf(ltext, sizeof ltext, "%s не підходить, спробуйте ще.\n%s", name, st->text);
    redraw(0);
}

static void lesson_step(int d)
{
    step += d;
    if (step < 0) {
        if (lesson == 0) { step = 0; return; }
        step = lessons[--lesson].count - 1;
    } else if (step >= lessons[lesson].count) {
        step = 0;
        if (++lesson >= lesson_count) { lesson = 0; go_to(S_LESSONS); return; }
    }
    open_step();
    go_to(S_LESSON);
}

/* ---- списки файлів ---- */

static void add_entry(const char *path, const char *name)
{
    if (entry_count % 32 == 0) {
        Entry *e = realloc(entries, (entry_count + 32) * sizeof *e);
        if (!e) return;
        entries = e;
    }
    snprintf(entries[entry_count].path, sizeof entries->path, "%s", path);
    snprintf(entries[entry_count++].title, sizeof entries->title, "%s", name);
}

static int newest(const struct dirent **a, const struct dirent **b) { return -strcoll((*a)->d_name, (*b)->d_name); }
static int is_sgf(const char *n) { size_t k = strlen(n); return k > 4 && !strcasecmp(n + k - 4, ".sgf"); }

/* games: партії з папки Go, нові згори; інакше збірки задач. */
static void read_folder(const char *dir, int games)
{
    struct dirent **e;
    char base[300], path[600], name[120];
    path_of("/Go", "");                               /* спершу створити батьківську папку */
    snprintf(base, sizeof base, "%s", path_of(dir, ""));
    int n = scandir(base, &e, NULL, games ? newest : alphasort);
    for (int i = 0; i < n; i++) {
        struct stat st;
#ifdef WITH_GGG
        if (!games && !strncmp(e[i]->d_name, "ggg-", 4)) { free(e[i]); continue; }     /* вже всередині */
#endif
        snprintf(path, sizeof path, "%s%s", base, e[i]->d_name);
        if (e[i]->d_name[0] != '.' && strlen(path) < sizeof entries->path && !stat(path, &st)) {
            if (games ? S_ISREG(st.st_mode) && is_sgf(e[i]->d_name) : S_ISDIR(st.st_mode) || is_sgf(e[i]->d_name)) {
                collection_title(path, name, sizeof name);
                if (games && strlen(name) >= 15 && name[4] == '-' && name[10] == '_')     /* 2026-12-23_1510 */
                    snprintf(name, sizeof name, "%.2s.%.2s.%.4s  %.2s:%.2s%s", e[i]->d_name + 8, e[i]->d_name + 5,
                             e[i]->d_name, e[i]->d_name + 11, e[i]->d_name + 13, name[15] ? "  (ще одна)" : "");
                add_entry(path, name);
            }
        }
        free(e[i]);
    }
    if (n >= 0) free(e);
}

/* Файл, де зберігається поступ збірки. */
static void progress_key(int i, char *out, size_t n)
{
    unsigned h = 5381;
    const char *base = i < BANK_LEVELS ? "bank" : strrchr(entries[i].path, '/');
    for (const char *c = base; *c; c++) h = h * 33 ^ (unsigned char)*c;
    snprintf(out, n, "tasks-%08x%d.txt", h, i < BANK_LEVELS ? i : 0);
}

static void add_progress(void)
{
    char key[40];
    for (int i = 0; i < entry_count; i++) {
        progress_key(i, key, sizeof key);
        FILE *f = fopen(path_of("/system/go-game", key), "r");
        int at, done = 0, all = 0, ch;
        if (!f) continue;
        if (fscanf(f, "%d ", &at) == 1) while ((ch = fgetc(f)) >= '0' && ch <= '2') { all++; done += ch == '1'; }
        fclose(f);
        size_t k = strlen(entries[i].title);
        if (all) snprintf(entries[i].title + k, sizeof entries->title - k, "   %d з %d", done, all);
    }
}

static void open_list(int which)
{
    entry_count = page = 0;
    if (which == S_PACKS) {
        for (int i = 0; i < BANK_LEVELS; i++) add_entry("", bank_names[i]);
#ifdef WITH_GGG
        for (int i = 0; i < GGG_LEVELS; i++) add_entry(ggg_files[i], ggg_names[i]);
#endif
        read_folder("/Go/problems", 0);
        add_progress();
    } else read_folder("/Go", 1);
    go_to(which);
}

/* ---- задачі ---- */

static void save_progress(void)
{
    if (!psolved) return;
    FILE *f = fopen(path_of("/system/go-game", pack_key), "w");
    if (!f) return;
    fprintf(f, "%d\n%s\n", pindex, psolved);
    fclose(f);
}

static void open_problem(int index)
{
    pindex = (index + pack.count) % pack.count;
    problem_free(&prob);
    pnode = phinted = pfailed = asked_explain = 0; plast = phint = pstray = GO_NONE; pstate = P_PLAY;
    /* вбудовані задачі всі в одному куті, тож повертаємо їх по-різному */
    if (problem_load(&prob, &pack, pindex, builtin ? pindex * 5 % 8 : 0)) {
        pstate = P_BROKEN;
        snprintf(ptext, sizeof ptext, "Цю задачу не вдалося прочитати");
        return;
    }
    pboard = prob.start;
    const char *t = prob.nodes[0].text;
    if (has_cyrillic(t) && strlen(t) < sizeof ptext) snprintf(ptext, sizeof ptext, "%s", t);
    else snprintf(ptext, sizeof ptext, "Ходять %s. Знайдіть найкращий хід", pboard.turn == BLACK_STONE ? "чорні" : "білі");
}

static int open_pack(int i)
{
    collection_close(&pack);
    free(psolved); psolved = NULL;
    builtin = i < BANK_LEVELS;
    const char *inside = builtin ? bank[i] : NULL;
#ifdef WITH_GGG
    /* поступ зберігається під тим самим ключем, що й для окремого файлу */
    if (!builtin && i < BANK_LEVELS + GGG_LEVELS) inside = ggg[i - BANK_LEVELS];
#endif
    if (inside ? collection_text(&pack, inside) : collection_open(&pack, entries[i].path)) return -1;
    pack_id = i;
    snprintf(pack_title, sizeof pack_title, "%s", entries[i].title);
    char *count = strstr(pack_title, "   ");               /* без лічильника «12 з 113» */
    if (count) *count = 0;
    progress_key(i, pack_key, sizeof pack_key);
    psolved = malloc(pack.count + 1);
    if (!psolved) return -1;
    memset(psolved, '0', pack.count);
    psolved[pack.count] = 0;
    int at = 0;
    FILE *f = fopen(path_of("/system/go-game", pack_key), "r");
    if (f) {
        if (fscanf(f, "%d ", &at) != 1 || at < 0 || at >= pack.count) at = 0;
        for (int k = 0, ch; k < pack.count && ((ch = fgetc(f)) >= '0' && ch <= '2'); k++) psolved[k] = ch;
        fclose(f);
    }
    for (int k = 0; k < pack.count && psolved[at] == '1'; k++) at = (at + 1) % pack.count;
    open_problem(at);
    return 0;
}

static void put_node(int n)
{
    pnode = n;
    plast = prob.nodes[n].move;
    pboard.turn = prob.nodes[n].color;
    board_play(&pboard, plast);
}

static void solved_now(void)
{
    pstate = P_SOLVED;
    char end[400];
    explain_end(&prob, pnode, end, sizeof end);
    if (!strncmp(end, "Правильно", strlen("Правильно")) || !strncmp(end, "Теж правильно", strlen("Теж правильно"))) snprintf(ptext, sizeof ptext, "%s", end);
    else snprintf(ptext, sizeof ptext, "Правильно! %s", end);
    if (phinted) snprintf(ptext + strlen(ptext), sizeof ptext - strlen(ptext), " Потім спробуйте без підказки.");
    if (!phinted) psolved[pindex] = '1';
    else if (psolved[pindex] == '0') psolved[pindex] = '2';
    save_progress();
}

/* Коротко, чому не вийшло: слова автора, якщо вони є далі в гілці. */
static void why_wrong(int n)
{
    static const char *const en[][2] = { { " ko", "Так буде лише ко, а можна краще." }, { "seki", "Так буде секі, а можна краще." },
                                         { "better", "Можна краще." } };
    char end[400] = "";
    for (; n; n = prob.nodes[n].child) {
        const char *t = prob.nodes[n].text;
        if (has_cyrillic(t) && strlen(t) < sizeof end) { snprintf(end, sizeof end, "%s", t); break; }
        for (int i = 0; t && i < 3 && !end[0]; i++) if (strcasestr(t, en[i][0])) snprintf(end, sizeof end, "%s", en[i][1]);
        if (end[0]) break;
        if (!prob.nodes[n].child) { explain_end(&prob, n, end, sizeof end); if (!has_cyrillic(end)) end[0] = 0; }
    }
    snprintf(ptext, sizeof ptext, "%s Чому так, покаже «Пояснення»", end[0] ? end : "Не вийшло.");
}

static void open_explain(void)
{
    if (pstate == P_BROKEN) return;
    if (pstate == P_PLAY && psolved[pindex] != '1' && !asked_explain) {
        asked_explain = 1;
        snprintf(ptext, sizeof ptext, "Пояснення покаже відповідь. Щоб відкрити, натисніть «Пояснення» ще раз");
        redraw(0);
        return;
    }
    free(ex);
    ex_count = explain_build(&prob, pfailed, pstray, &ex);
    if (!ex_count) return;
    if (pstate != P_SOLVED) phinted = 1;
    if (psolved[pindex] == '0') { psolved[pindex] = '2'; save_progress(); }
    ex_at = 0;
    go_to(S_EXPLAIN);
}

static void turn_page(int d)
{
    if (ex_at + d < 0 || ex_at + d >= ex_count) return;
    ex_at += d;
    redraw(1);
}

static void tap_problem(int x, int y)
{
    int p = point_at(x, y);
    if (p < 0 || pstate != P_PLAY || pboard.at[p]) return;
    if (!board_legal(&pboard, p)) snprintf(ptext, sizeof ptext, "Сюди ходити не можна");
    else {
        int n = problem_child(&prob, pnode, p);
        phint = GO_NONE;
        if (!n) {
            board_play(&pboard, p); plast = p;
            pstate = P_FAILED; pfailed = pnode; pstray = p;
            snprintf(ptext, sizeof ptext, "Цей хід не веде до мети. Чому так, покаже «Пояснення»");
        } else {
            put_node(n);
            if (prob.nodes[n].right) solved_now();
            else {
                int good = prob.nodes[n].good, r = problem_reply(&prob, n);
                if (r) put_node(r);
                if (r && prob.nodes[r].right) solved_now();
                else if (!good) { pstate = P_FAILED; pfailed = n; why_wrong(n); }
                else snprintf(ptext, sizeof ptext, "Добре! Продовжуйте");
            }
        }
    }
    redraw(0);
}

static void problem_hint(void)
{
    if (pstate != P_PLAY) return;
    for (int c = prob.nodes[pnode].child; c; c = prob.nodes[c].next)
        if (prob.nodes[c].good) { phint = prob.nodes[c].move; phinted = 1; break; }
    redraw(0);
}

/* ---- розбір партій ---- */

static void show_move(int n)
{
    if (asked) cancel_engine();
    clear_marks();
    if (n < 0) n = 0;
    if (n > record.count) n = record.count;
    view = record;
    game_truncate(&view, n);
    if (n == record.count && record.result[0]) result_text(record.result, rtext, sizeof rtext);
    else if (n && game_last(&view) == GO_PASS) snprintf(rtext, sizeof rtext, "Пас");
    else rtext[0] = 0;
}

static void archive_unfinished(void)
{
    if (game.count > 1 && !game.result[0]) export_game();
}

static void play_here(void)
{
    cancel_engine();
    archive_unfinished();
    int n = view.count;
    while (n > 0 && view.moves[n - 1] == GO_PASS) n--;
    game_truncate(&view, n);
    if (view.mode == MODE_TWO) {                      /* чужу партію дограємо проти комп'ютера */
        view.mode = MODE_ENGINE; view.human = view.board.turn; view.level = draft.level;
        memset(view.name, 0, sizeof view.name);
    }
    view.counted = 1;                                 /* у статистику лише чесні партії */
    game = view;
    next_turn("");
    go_to(S_GAME);
}

/* ---- дотики ---- */

static void quit(void) { autosave(); cancel_engine(); engine_stop(); CloseApp(); }

static void press(int id)
{
    if (id >= B_ENTRY) {
        int i = id - B_ENTRY;
        if (screen == S_GRID) { open_problem(i); save_progress(); go_to(S_PROBLEM); return; }
        if (screen == S_PACKS) {
            if (!open_pack(i)) { go_to(S_PROBLEM); return; }
            snprintf(entries[i].title, sizeof entries->title, "Не вдалося прочитати цю збірку");
        } else {
            static Game loaded;
            if (!sgf_load(&loaded, entries[i].path)) {
                cancel_engine();
                record = loaded; show_move(0); go_to(S_REVIEW); return;
            }
            snprintf(entries[i].title, sizeof entries->title, "Не вдалося прочитати цей файл");
        }
        redraw(0);
        return;
    }
    if (id >= B_KOMI) { draft.komi = (id - B_KOMI) / 2.0; redraw(0); return; }
    if (id >= B_LESSON) { lesson = id - B_LESSON; step = 0; open_step(); go_to(S_LESSON); return; }
    if (id >= B_MODE) {
        if (id >= B_HANDICAP) { draft.handicap = id - B_HANDICAP; draft.komi = draft.handicap ? 0.5 : 6.5; }
        else if (id >= B_LEVEL) draft.level = id - B_LEVEL;
        else if (id >= B_COLOR) draft.human = id - B_COLOR;
        else if (id >= B_SIZE) draft.size = id - B_SIZE;
        else draft.mode = id - B_MODE;
        if (draft.handicap > max_handicap(draft.size)) { draft.handicap = 0; draft.komi = 6.5; }
        redraw(0);
        return;
    }
    switch (id) {
    case B_PASS:
        if (asked || engine_turn()) return;
        game_play(&game, GO_PASS); next_turn(""); redraw(0); break;
    case B_UNDO: undo(); redraw(0); break;
    case B_HINT: case B_ESTIMATE:
        if (asked) return;
        if (screen == S_REVIEW) (id == B_HINT ? ask_hint : ask_estimate)(&view, rtext);
        else if (engine_turn()) return;
        else (id == B_HINT ? ask_hint : ask_estimate)(&game, status);
        redraw(0); break;
    case B_RESUME: resume_play(); redraw(1); break;
    case B_FINISH: {
        if (!have_dead) return;
        Score sc; char r[16];
        score_count(&game.board, dead, game.komi, &sc);
        score_result(&sc, r, sizeof r);
        finish(r); redraw(1); break;
    }
    case B_MENU: notice[0] = 0; go_to(S_MENU); break;
    case B_CONTINUE: go_to(S_GAME); break;
    case B_NEW: go_to(S_NEW); break;
    case B_START:
        cancel_engine();
        archive_unfinished();
        game_init(&game, draft.size, draft.mode, draft.human, draft.level, draft.handicap);
        game.komi = draft.komi;
        save_settings();
        next_turn(""); go_to(S_GAME); break;
    case B_LESSONS: case B_LIST: go_to(S_LESSONS); break;
    case B_SAVE: {
        const char *name = export_game();
        if (name) snprintf(notice, sizeof notice, "Збережено: папка Go, файл %s", name);
        else snprintf(notice, sizeof notice, "Не вдалося зберегти: перевірте вільне місце");
        redraw(0); break;
    }
    case B_RESIGN: {
        cancel_engine();
        int loser = game.mode == MODE_ENGINE ? game.human : game.board.turn;
        finish(loser == BLACK_STONE ? "W+R" : "B+R"); go_to(S_GAME); break;
    }
    case B_CONFIRM: confirm_moves = !confirm_moves; ghost = GO_NONE; save_settings(); redraw(0); break;
    case B_ATARI: warn_atari = !warn_atari; save_settings(); redraw(0); break;
    case B_PACKS: open_list(S_PACKS); break;
    case B_GAMES: open_list(S_GAMES); break;
    case B_STATS: go_to(S_STATS); break;
    case B_PAGE_BACK: page = (page + page_count() - 1) % page_count(); redraw(1); break;
    case B_PAGE_NEXT: page = (page + 1) % page_count(); redraw(1); break;
    case B_RETRY: open_problem(pindex); redraw(0); break;
    case B_PHINT: problem_hint(); break;
    case B_EXPLAIN: open_explain(); break;
    case B_EX_CLOSE: go_to(S_PROBLEM); break;
    case B_EX_BACK: turn_page(-1); break;
    case B_EX_NEXT: turn_page(1); break;
    case B_GRID: cells_page = pindex / CELLS; go_to(S_GRID); break;
    case B_CELLS_BACK: if (cells_page) { cells_page--; redraw(1); } break;
    case B_CELLS_NEXT: if ((cells_page + 1) * CELLS < pack.count) { cells_page++; redraw(1); } break;
    case B_PPREV: open_problem(pindex - 1); save_progress(); redraw(1); break;
    case B_PNEXT: open_problem(pindex + 1); save_progress(); redraw(1); break;
    case B_REVIEW: record = game; show_move(record.count); go_to(S_REVIEW); break;
    case B_BACK10: show_move(view.count - 10); redraw(0); break;
    case B_BACK1: show_move(view.count - 1); redraw(0); break;
    case B_FWD1: show_move(view.count + 1); redraw(0); break;
    case B_FWD10: show_move(view.count + 10); redraw(0); break;
    case B_PLAY_HERE: play_here(); break;
    case B_PREV: lesson_step(-1); break;
    case B_NEXT: lesson_step(1); break;
    case B_EXIT: quit(); break;
    }
}

static void tap(int x, int y)
{
    for (int i = 0; i < button_count; i++) {
        Button *b = &buttons[i];
        if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h) { press(b->id); return; }
    }
    if (screen == S_GAME) tap_game(x, y);
    if (screen == S_LESSON) tap_lesson(x, y);
    if (screen == S_PROBLEM) tap_problem(x, y);
}

static void init(void)
{
    SetPanelType(0);
    SetOrientation(0);
    W = ScreenWidth(); H = ScreenHeight();
    f_small = OpenFont(DEFAULTFONT, u(34), 1);
    f_text = OpenFont(DEFAULTFONT, u(44), 1);
    f_bold = OpenFont(DEFAULTFONTB, u(46), 1);
    f_big = OpenFont(DEFAULTFONTB, u(68), 1);
    srand(time(NULL));
    load_settings();
    load_stats();
    /* запасні копії лишаються, якщо рідер вимкнувся саме під час запису */
    if (sgf_load(&game, path_of("/system/go-game", "autosave.sgf")) &&
        sgf_load(&game, path_of("/system/go-game", "autosave.sgf.tmp")) &&
        sgf_load(&game, path_of("/system/go-game", "autosave.sgf.bak"))) {
        game_init(&game, draft.size, draft.mode, draft.human, draft.level, draft.handicap);
        game.komi = draft.komi;
    }
    next_turn("");
}

static int handler(int type, int a, int b)
{
    static int down;   /* ігнорує відпускання пальця, що запустив програму */
    switch (type) {
    case EVT_INIT: init(); break;
    case EVT_SHOW: redraw(1); break;
    case EVT_POINTERDOWN: down = 1; return 1;
    case EVT_POINTERCANCEL: down = 0; return 1;
    case EVT_POINTERUP: if (down) { down = 0; tap(a, b); } return 1;
    case EVT_KEYPRESS:
        if (a == IV_KEY_HOME) { quit(); return 1; }
        if (a == IV_KEY_BACK || a == IV_KEY_MENU) { notice[0] = 0; go_to(screen == S_GAME ? S_MENU : S_GAME); return 1; }
        if (screen == S_LESSON && (a == IV_KEY_NEXT || a == IV_KEY_PREV)) { lesson_step(a == IV_KEY_NEXT ? 1 : -1); return 1; }
        if (screen == S_REVIEW && (a == IV_KEY_NEXT || a == IV_KEY_PREV)) { press(a == IV_KEY_NEXT ? B_FWD1 : B_BACK1); return 1; }
        if (screen == S_EXPLAIN && (a == IV_KEY_NEXT || a == IV_KEY_PREV)) { turn_page(a == IV_KEY_NEXT ? 1 : -1); return 1; }
        if (screen == S_PROBLEM && (a == IV_KEY_NEXT || a == IV_KEY_PREV)) { press(a == IV_KEY_NEXT ? B_PNEXT : B_PPREV); return 1; }
        break;
    case EVT_EXIT: engine_stop(); break;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "--engine")) return engine_child();
    OpenScreen();
    InkViewMain(handler);
    return 0;
}
