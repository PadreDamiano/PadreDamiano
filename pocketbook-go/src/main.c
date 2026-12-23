/* Гра ґо для PocketBook: екрани та дотики. Ліцензія GPLv3 (через GNU Go). */
#include "engine.h"
#include "go.h"
#include "lessons.h"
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

enum { S_GAME, S_MENU, S_NEW, S_LESSONS, S_LESSON };
enum { ASK_NOTHING, ASK_MOVE, ASK_HINT, ASK_DEAD };
enum {
    B_PASS = 1, B_UNDO, B_HINT, B_MENU, B_RESUME, B_FINISH, B_NEW, B_CONTINUE, B_LESSONS, B_SAVE,
    B_RESIGN, B_CONFIRM, B_EXIT, B_START, B_PREV, B_NEXT, B_LIST,
    B_MODE = 100, B_SIZE = 200, B_COLOR = 300, B_LEVEL = 400, B_HANDICAP = 500, B_LESSON = 600
};

typedef struct { int x, y, w, h, id; } Button;
typedef struct { int x, y, cell, size; } Grid;   /* x, y: перетин A-верх */

static int W, H, screen = S_GAME, updates;
static ifont *f_small, *f_text, *f_bold, *f_big;
static Button buttons[48];
static int button_count;
static Grid grid;

static Game game, draft;                 /* draft: параметри на екрані «Нова гра» */
static int ghost = GO_NONE, hint = GO_NONE, asked, confirm_moves = 1, lessons_done;
static unsigned char dead[GO_POINTS];
static int have_dead;
static char status[256], notice[160];   /* рядок під дошкою і рядок у меню */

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
    fprintf(f, "confirm=%d\nlessons=%d\nmode=%d\nsize=%d\nhuman=%d\nlevel=%d\nhandicap=%d\n",
            confirm_moves, lessons_done, draft.mode, draft.size, draft.human, draft.level, draft.handicap);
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
        if (!strcmp(key, "lessons")) lessons_done = v;
        if (!strcmp(key, "mode")) draft.mode = v == MODE_TWO;
        if (!strcmp(key, "size") && (v == 9 || v == 13 || v == 19)) draft.size = v;
        if (!strcmp(key, "human") && (v == 1 || v == 2)) draft.human = v;
        if (!strcmp(key, "level") && v >= 1 && v <= 10) draft.level = v;
        if (!strcmp(key, "handicap") && v >= 2 && v <= max_handicap(draft.size)) draft.handicap = v;
    }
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

static int gx(int p) { return grid.x + p % grid.size * grid.cell; }
static int gy(int p) { return grid.y + p / grid.size * grid.cell; }

static void draw_board(const Board *b, int left, int top, int side)
{
    int n = b->size, cell = side / (n + 1), len = (n - 1) * cell;
    grid = (Grid){ left + (side - len) / 2, top + (side - len) / 2, cell, n };
    for (int i = 0; i < n; i++) {
        int t = i == 0 || i == n - 1 ? 4 : 2;
        FillArea(grid.x - 1, grid.y + i * cell - t / 2, len + 2, t, INK);
        FillArea(grid.x + i * cell - t / 2, grid.y - 1, t, len + 2, INK);
        char s[12] = { 'A' + i + (i >= 8), 0 };
        int o = cell * 47 / 100 + u(28), k = u(56);   /* одразу за крайнім каменем */
        text(grid.x + i * cell - k / 2, grid.y + len + o - k / 2, k, k, s, f_small, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
        snprintf(s, sizeof s, "%d", n - i);
        text(grid.x - o - k / 2, grid.y + i * cell - k / 2, k, k, s, f_small, DARK, ALIGN_CENTER | VALIGN_MIDDLE);
    }
    int lo = n >= 13 ? 3 : 2, stars[3] = { lo, n / 2, n - 1 - lo };
    for (int i = 0; i < 9; i++) {
        if (n == 9 && i % 2) continue;
        disc(grid.x + stars[i % 3] * cell, grid.y + stars[i / 3] * cell, u(n == 19 ? 7 : 9), INK, PAPER);
    }
    for (int p = 0; p < n * n; p++)
        if (b->at[p]) stone(gx(p), gy(p), cell * 47 / 100, b->at[p]);
}

/* Квадратик на точці: своя територія, підказка, останній хід. */
static void mark(int p, int half, int color, int hollow)
{
    int x = gx(p), y = gy(p);
    FillArea(x - half, y - half, 2 * half, 2 * half, color);
    if (hollow) FillArea(x - half + 5, y - half + 5, 2 * half - 10, 2 * half - 10, PAPER);
}

static void draw_side(int y, int color)
{
    char s[120];
    int active = !game.result[0] && !game_over(&game) && game.board.turn == color;
    if (active) FillArea(0, y, u(14), u(100), INK);
    stone(u(80), y + u(50), u(36), color);
    if (game.mode == MODE_TWO) snprintf(s, sizeof s, "%s", color == BLACK_STONE ? "Чорні" : "Білі");
    else if (color == game.human) snprintf(s, sizeof s, "Ви");
    else snprintf(s, sizeof s, "GNU Go, рівень %d", game.level);
    text(u(150), y, u(640), u(100), s, active ? f_bold : f_text, INK, ALIGN_LEFT | VALIGN_MIDDLE);
    snprintf(s, sizeof s, "Полонених: %d", game.board.captures[color]);
    text(u(800), y, u(340), u(100), s, f_text, INK, ALIGN_LEFT | VALIGN_MIDDLE);
}

static void number(char *out, size_t n, double v)
{
    snprintf(out, n, v == (int)v ? "%.0f" : "%.1f", v);
    for (char *c = out; *c; c++) if (*c == '.') *c = ',';
}

static void result_text(char *out, size_t n)
{
    const char *who = game.result[0] == 'B' ? "Чорні" : "Білі";
    if (game.result[2] == 'R') { snprintf(out, n, "%s виграли: суперник здався", who); return; }
    char v[16]; number(v, sizeof v, atof(game.result + 2));
    snprintf(out, n, "%s виграли на %s", who, v);
}

static void draw_game(void)
{
    char s[256];
    int scoring = game_over(&game) && !game.result[0], over = game.result[0] != 0;
    draw_side(u(10), BLACK_STONE);
    draw_side(u(115), WHITE_STONE);
    snprintf(s, sizeof s, "Хід %d", game.count);
    text(u(1140), u(10), u(240), u(100), s, f_text, INK, ALIGN_RIGHT | VALIGN_MIDDLE);
    FillArea(0, u(224), W, 2, INK);

    int bottom = H - u(144), line = u(110), top = u(230);
    int side = bottom - line - top < W ? bottom - line - top : W;
    int left = (W - side) / 2;
    draw_board(&game.board, left, top, side);
    int cell = grid.cell, last = game_last(&game);

    if (have_dead && (scoring || over)) {
        Score sc;
        score_count(&game.board, dead, game_komi(&game), &sc);
        for (int p = 0; p < game.size * game.size; p++) {
            if (sc.owner[p]) {
                int k = cell / 7;
                mark(p, k + 3, sc.owner[p] == WHITE_STONE ? INK : PAPER, 0);
                mark(p, k, sc.owner[p] == WHITE_STONE ? PAPER : INK, 0);
            }
        }
        if (scoring) {
            char b[16], w[16];
            number(b, sizeof b, sc.total[1]); number(w, sizeof w, sc.total[2]);
            snprintf(status, sizeof status, "Чорні %s : %s Білі. Торкніться мертвих груп", b, w);
        }
    } else if (last >= 0) {
        disc(gx(last), gy(last), cell / 7, game.board.at[last] == BLACK_STONE ? PAPER : INK,
             game.board.at[last] == BLACK_STONE ? INK : PAPER);
    }
    if (hint >= 0) mark(hint, cell / 4, INK, 1);
    if (ghost >= 0) {
        int x = gx(ghost), y = gy(ghost), r = cell * 47 / 100;
        disc(x, y, r, MID, PAPER);
        if (game.board.turn == WHITE_STONE) disc(x, y, r - u(9), PAPER, MID);
    }
    if (over) result_text(status, sizeof status);
    text(u(24), bottom - line, W - u(48), line, status, over ? f_bold : f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE);

    if (scoring) {
        const char *n[] = { "Грати далі", "Готово", "Меню" };
        int id[] = { B_RESUME, B_FINISH, B_MENU };
        button_row(bottom, 3, n, id);
    } else if (over) {
        const char *n[] = { "Нова гра", "Назад", "Меню" };
        int id[] = { B_NEW, B_UNDO, B_MENU };
        button_row(bottom, 3, n, id);
    } else {
        const char *n[] = { "Пас", "Назад", "Підказка", "Меню" };
        int id[] = { B_PASS, B_UNDO, B_HINT, B_MENU };
        button_row(bottom, 4, n, id);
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
    const char *confirm = confirm_moves ? "Підтверджувати хід другим дотиком: так" : "Підтверджувати хід другим дотиком: ні";
    const char *n[] = { "До гри", "Нова гра", "Уроки", "Зберегти партію", "Здатися", confirm, "Вихід" };
    int id[] = { B_CONTINUE, B_NEW, B_LESSONS, B_SAVE, B_RESIGN, B_CONFIRM, B_EXIT }, y = u(200);
    for (int i = 0; i < 7; i++) {
        if (id[i] == B_RESIGN && (game.result[0] || game_over(&game))) continue;
        button(u(100), y, W - u(200), u(130), n[i], id[i], 0);
        y += u(160);
    }
    text(u(100), y, W - u(200), u(150), notice, f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE);
    text(u(60), H - u(130), W - u(120), u(110),
         "Рушій: GNU Go 3.8, Free Software Foundation. Вільна програма, ліцензія GPLv3, без жодних гарантій.",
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
        y = choices(y, "Рівень комп'ютера", 10, l, B_LEVEL, lv, draft.level);
    }
    const char *h[] = { "Без", "2", "3", "4", "5", "6", "7", "8", "9" };
    int hv[] = { 0, 2, 3, 4, 5, 6, 7, 8, 9 };
    y = choices(y, "Фора для чорних", max_handicap(draft.size), h, B_HANDICAP, hv, draft.handicap);
    if (draft.mode == MODE_ENGINE && draft.size == 19 && draft.level >= 6)
        text(u(60), y, W - u(120), u(110), "На 19×19 на високому рівні комп'ютер може думати довго.", f_text, DARK, ALIGN_LEFT | VALIGN_MIDDLE);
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
    }
    if (full || ++updates >= 24) { updates = 0; FullUpdate(); }   /* прибирає сліди e-ink */
    else PartialUpdate(0, 0, W, H);
}

static void go_to(int s) { screen = s; redraw(1); }

/* ---- перебіг партії ---- */

static void poll_engine(void);

static int ask(int what, int level, const char *cmd)
{
    ghost = hint = GO_NONE;
    if (engine_ask(&game, level, cmd)) {
        asked = ASK_NOTHING;
        snprintf(status, sizeof status, "Комп'ютерний суперник не запустився");
        return -1;
    }
    asked = what;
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
    ghost = hint = GO_NONE;
    have_dead = 0;
    status[0] = 0;
    if (game.result[0]) { autosave(); return; }
    if (game_over(&game)) {
        snprintf(status, sizeof status, "Гру завершено, рахую…");
        memset(dead, 0, sizeof dead);
        autosave();
        if (ask(ASK_DEAD, 5, "final_status_list dead")) have_dead = 1;
        return;
    }
    if (engine_turn()) {
        snprintf(status, sizeof status, "Комп'ютер думає…");
        autosave();
        ask(ASK_MOVE, game.level, game.board.turn == BLACK_STONE ? "genmove b" : "genmove w");
        return;
    }
    snprintf(status, sizeof status, "%s%s", prefix,
             game.mode == MODE_ENGINE ? "Ваш хід" : game.board.turn == BLACK_STONE ? "Ходять чорні" : "Ходять білі");
    autosave();
}

static void finish(const char *result)
{
    snprintf(game.result, sizeof game.result, "%s", result);
    autosave();
    export_game();
}

static void poll_engine(void)
{
    char r[4096];
    int s = engine_poll(r, sizeof r), what = asked;
    if (s == ENGINE_WAIT) { SetWeakTimer("go-engine", poll_engine, 100); return; }
    asked = ASK_NOTHING;
    iv_sleepmode(1);
    if (s != ENGINE_DONE) {
        if (what == ASK_DEAD) have_dead = 1;
        snprintf(status, sizeof status, "Комп'ютер не відповів. Натисніть «Назад» і спробуйте ще раз");
    } else if (what == ASK_MOVE) {
        if (!strncasecmp(r, "resign", 6)) {
            finish(game.board.turn == BLACK_STONE ? "W+R" : "B+R");
        } else {
            int p = point_parse(game.size, r);
            if (p == GO_NONE || game_play(&game, p) < 0)
                snprintf(status, sizeof status, "Комп'ютер відповів незрозуміло: %.20s", r);
            else next_turn(p == GO_PASS ? "Комп'ютер спасував. " : "");
        }
    } else if (what == ASK_HINT) {
        hint = point_parse(game.size, r);
        if (hint >= 0) snprintf(status, sizeof status, "Підказка: %.7s", r);
        else snprintf(status, sizeof status, hint == GO_PASS ? "Підказка: можна пасувати" : "Підказка: становище дуже важке");
    } else if (what == ASK_DEAD) {
        for (char *t = strtok(r, " \n"); t; t = strtok(NULL, " \n")) {
            int p = point_parse(game.size, t);
            if (p >= 0) dead[p] = 1;
        }
        have_dead = 1;
    }
    if (screen == S_GAME) redraw(what == ASK_DEAD);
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
        int first = game.handicap ? WHITE_STONE : BLACK_STONE;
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
    int c = (x - grid.x + grid.cell / 2), r = (y - grid.y + grid.cell / 2);
    if (c < 0 || r < 0) return GO_NONE;
    c /= grid.cell; r /= grid.cell;
    return c < grid.size && r < grid.size ? r * grid.size + c : GO_NONE;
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
        ghost = p; hint = GO_NONE;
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

/* ---- дотики ---- */

static void quit(void) { autosave(); cancel_engine(); engine_stop(); CloseApp(); }

static void press(int id)
{
    if (id >= B_LESSON) { lesson = id - B_LESSON; step = 0; open_step(); go_to(S_LESSON); return; }
    if (id >= B_MODE) {
        if (id >= B_HANDICAP) draft.handicap = id - B_HANDICAP;
        else if (id >= B_LEVEL) draft.level = id - B_LEVEL;
        else if (id >= B_COLOR) draft.human = id - B_COLOR;
        else if (id >= B_SIZE) draft.size = id - B_SIZE;
        else draft.mode = id - B_MODE;
        if (draft.handicap > max_handicap(draft.size)) draft.handicap = 0;
        redraw(0);
        return;
    }
    switch (id) {
    case B_PASS:
        if (asked || engine_turn()) return;
        game_play(&game, GO_PASS); next_turn(""); redraw(0); break;
    case B_UNDO: undo(); redraw(0); break;
    case B_HINT:
        if (asked || engine_turn()) return;
        snprintf(status, sizeof status, "Шукаю підказку…");
        ask(ASK_HINT, game.level > 5 ? game.level : 5, game.board.turn == BLACK_STONE ? "reg_genmove b" : "reg_genmove w");
        redraw(0); break;
    case B_RESUME: resume_play(); redraw(1); break;
    case B_FINISH: {
        if (!have_dead) return;
        Score sc; char r[16];
        score_count(&game.board, dead, game_komi(&game), &sc);
        score_result(&sc, r, sizeof r);
        finish(r); redraw(1); break;
    }
    case B_MENU: notice[0] = 0; go_to(S_MENU); break;
    case B_CONTINUE: go_to(S_GAME); break;
    case B_NEW: go_to(S_NEW); break;
    case B_START:
        cancel_engine();
        game_init(&game, draft.size, draft.mode, draft.human, draft.level, draft.handicap);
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
    load_settings();
    if (sgf_load(&game, path_of("/system/go-game", "autosave.sgf")))
        game_init(&game, draft.size, draft.mode, draft.human, draft.level, draft.handicap);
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
