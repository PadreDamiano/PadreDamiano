/* Пригоди: інтерактивні історії для PocketBook. Екрани, гортання, збереження. Ліцензія MIT. */
#include "ink.h"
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

extern const char BUILTIN[];                 /* вбудована історія (JSON), див. tools/build.sh */

enum { S_LIST, S_READ, S_MENU, S_ABOUT };
enum { B_MENU = 1, B_BACK, B_UNDO, B_RESTART, B_SMALLER, B_BIGGER, B_LIST, B_ABOUT, B_EXIT, B_PREV, B_NEXT, B_LPREV, B_LNEXT,
    B_CHOICE = 1000, B_STORY = 2000 };

typedef struct { int x, y, w, h, id; } Button;
typedef struct { char key[80], path[300], title[160], author[120], *about; int found, total, turns; char bad[200]; } Entry;

/* Рядок на сторінці: шматок тексту, назва обраного варіанта, проміжок або кнопка вибору. */
enum { I_LINE, I_PICK, I_GAP, I_CHOICE, I_END };
typedef struct { int kind, h, arg; const char *s; int len, italic; } Item;
typedef struct { char *text, *pick; Item *item; int count, body, reserve, page, live; } Turn;   /* body: елементи без кнопок */
typedef struct { int turn, item; } Spot;

static int W, H, screen, updates, size = 2, notice_kind;
static ifont *f_small, *f_text, *f_bold, *f_big, *f_body, *f_ital;
static const int SIZES[] = { 38, 44, 50, 58, 66 };
static Button buttons[64]; static int button_count;
static Entry *list; static int list_count, list_page, cur = -1;
static char last_key[80];

static Story *story; static int seed; static unsigned char *path; static int path_len, path_cap;
static Turn *turns; static int turn_count, turn_cap;
static Spot *pages; static int page_count, page_cap, page;
static unsigned *seen; static int seen_count, seen_cap; static unsigned ends_found[8];
static char notice[300];

static int u(int v) { return v * W / 1404; }
static void *more(void *p, int n, int *cap, size_t one)
{
    if (n < *cap) return p;
    *cap = *cap ? *cap * 2 : 32; p = realloc(p, *cap * one); if (!p) abort();
    return p;
}

/* ---- файли ---- */

static const char *path_of(const char *dir, const char *name, const char *ext)
{
    static char p[400]; const char *base = getenv("STORY_DATA_DIR");
    snprintf(p, sizeof p, "%s%s", base ? base : FLASHDIR, dir);
    iv_mkdir(p, 0777);
    size_t n = strlen(p); snprintf(p + n, sizeof p - n, "/%s%s", name, ext);
    return p;
}
/* Спершу повний запис поруч, потім заміна: вимкнення посеред запису не псує збереження. */
static int write_file(const char *name, const char *ext, const char *data)
{
    char tmp[420], real[400]; int ok;
    snprintf(real, sizeof real, "%s", path_of("/system/prygody", name, ext)); snprintf(tmp, sizeof tmp, "%s.tmp", real);
    FILE *f = fopen(tmp, "w"); if (!f) return 0;
    ok = fputs(data, f) >= 0 && !fflush(f) && !fsync(fileno(f)); ok = !fclose(f) && ok;
    return ok && !rename(tmp, real);
}
static char *read_file(const char *p)
{
    FILE *f = fopen(p, "rb"); if (!f) return NULL;
    size_t n = 0, cap = 1 << 16; char *b = malloc(cap);
    for (size_t k; b && (k = fread(b + n, 1, cap - n - 1, f)) > 0;) { n += k; if (n > (32u << 20)) { free(b); b = NULL; break; } if (cap - n < 2) b = realloc(b, cap *= 2); }
    fclose(f); if (b) b[n] = 0;
    return b;
}

static void save_settings(void) { char b[160]; snprintf(b, sizeof b, "size=%d\nlast=%s\n", size, last_key); write_file("settings", ".txt", b); }
static void load_settings(void)
{
    char *b = read_file(path_of("/system/prygody", "settings", ".txt")); if (!b) return;
    char *p = strstr(b, "size="); int v;
    if (p && sscanf(p, "size=%d", &v) == 1 && v >= 0 && v < 5) size = v;
    if ((p = strstr(b, "last="))) sscanf(p, "last=%79s", last_key);
    free(b);
}

static void save_story(void)
{
    char *b = malloc(path_len * 4 + 100), *w = b; if (!b) return;
    w += sprintf(w, "ink1 %08x %d %d\n", ink_hash(story), seed, path_len);
    for (int i = 0; i < path_len; i++) w += sprintf(w, "%d ", path[i]);
    strcpy(w, "\n");
    if (!write_file(list[cur].key, ".save", b)) snprintf(notice, sizeof notice, "Не вдалося зберегти: перевірте вільне місце на рідері.");
    free(b);
}
/* Скільки виборів у збереженні; -1, якщо його немає або воно від іншої редакції історії. */
static int load_save(const char *key, unsigned hash, int take)
{
    char *b = read_file(path_of("/system/prygody", key, ".save")), *p = b; unsigned h; int sd, n, off;
    if (!b) return -1;
    if (sscanf(b, "ink1 %x %d %d%n", &h, &sd, &n, &off) != 3 || h != hash || n < 0) { free(b); return -1; }
    p += off;
    for (int i = 0; i < n; i++) {
        char *e; long v = strtol(p, &e, 10);
        if (e == p || v < 0 || v > 63) { free(b); return -1; }
        if (take) { path = more(path, i, &path_cap, 1); path[i] = v; }
        p = e;
    }
    if (take) { path_len = n; seed = sd; }
    free(b);
    return n;
}

static void save_seen(void)
{
    char *b = malloc(seen_count * 9 + 200), *w = b; if (!b) return;
    w += sprintf(w, "seen1"); for (int i = 0; i < 8; i++) w += sprintf(w, " %x", ends_found[i]);
    for (int i = 0; i < seen_count; i++) w += sprintf(w, "\n%x", seen[i]);
    strcpy(w, "\n"); write_file(list[cur].key, ".seen", b); free(b);
}
static int load_seen(const char *key)        /* повертає кількість знайдених кінцівок */
{
    char *b = read_file(path_of("/system/prygody", key, ".seen")), *p; int n = 0;
    memset(ends_found, 0, sizeof ends_found); seen_count = 0;
    if (b && !strncmp(b, "seen1", 5)) {
        p = b + 5;
        for (int i = 0; i < 8; i++) { ends_found[i] = strtoul(p, &p, 16); n += __builtin_popcount(ends_found[i]); }
        for (char *e; ; p = e) { unsigned v = strtoul(p, &e, 16); if (e == p) break; seen = more(seen, seen_count, &seen_cap, sizeof *seen); seen[seen_count++] = v; }
    }
    free(b);
    return n;
}
static int is_seen(unsigned id) { for (int i = 0; i < seen_count; i++) if (seen[i] == id) return 1; return 0; }

/* ---- малювання ---- */

static void text(int x, int y, int w, int h, const char *s, ifont *f, int color, int flags) { SetFont(f, color); DrawTextRect(x, y, w, h, s, flags); }
static void hit(int x, int y, int w, int h, int id) { if (button_count < 64) buttons[button_count++] = (Button){ x, y, w, h, id }; }
static void frame(int x, int y, int w, int h) { FillArea(x, y, w, h, INK); FillArea(x + 3, y + 3, w - 6, h - 6, PAPER); }
static void button(int x, int y, int w, int h, const char *s, int id)
{
    frame(x, y, w, h); text(x + 6, y, w - 12, h, s, f_text, INK, ALIGN_CENTER | VALIGN_MIDDLE); hit(x, y, w, h, id);
}

#define MARGIN u(84)
#define TOP    u(150)
#define BOTTOM (H - u(130))
#define PAD    u(30)
static int body_h(void) { return u(SIZES[size]) * 7 / 5; }

static int word_width(const char *s, int len, ifont *f)
{
    char b[300]; if (len > 299) len = 299;
    memcpy(b, s, len); b[len] = 0; SetFont(f, INK);
    return StringWidth(b);
}
static int markup(const char *s) { return !strncmp(s, "<i>", 3) ? 3 : !strncmp(s, "</i>", 4) ? 4 : !strncmp(s, "<b>", 3) ? 3 : !strncmp(s, "</b>", 4) ? 4 : 0; }
/* Скільки байтів тексту вміщується в рядок завширшки w. draw: одразу малює. Курсив <i> діє й у наступних рядках. */
static int lay(const char *s, int len, int w, int *italic, int draw, int x, int y, int color)
{
    int used = 0, i = 0, last = 0, it = *italic, last_it = it;
    int space = word_width("н н", strlen("н н"), f_body) - 2 * word_width("н", strlen("н"), f_body);
    while (i < len) {
        int ww = 0, j = i, k = it, gap = i ? space : 0;
        while (j < len && s[j] == ' ') j++;
        while (j < len && s[j] != ' ') {     /* слово може складатися з прямих і курсивних частин */
            int m = markup(s + j); if (m) { if (s[j + m - 2] == 'i') k = m == 3; j += m; continue; }
            int e = j; while (e < len && s[e] != ' ' && !markup(s + e)) e++;
            ifont *f = k ? f_ital : f_body; int pw = word_width(s + j, e - j, f);
            if (pw > w && !used && !ww) {    /* слово, довше за рядок: ріжемо по літерах */
                e = j; do { e++; while (e < len && (s[e] & 0xc0) == 0x80) e++; } while (e < len && word_width(s + j, e - j, f) < w * 9 / 10);
                pw = word_width(s + j, e - j, f);
                if (draw) { char b[300]; snprintf(b, sizeof b, "%.*s", e - j, s + j); SetFont(f, color); DrawString(x, y, b); }
                *italic = k; return e;
            }
            if (draw && used + gap + ww + pw <= w) { char b[300]; snprintf(b, sizeof b, "%.*s", e - j, s + j); SetFont(f, color); DrawString(x + used + gap + ww, y, b); }
            ww += pw; j = e;
        }
        if (used + gap + ww > w && last) break;
        used += gap + ww; i = j; it = k; last = i; last_it = it;
    }
    *italic = last_it;
    while (last < len && s[last] == ' ') last++;
    return last;
}

/* ---- верстка ---- */

static Item *add_item(Turn *t, int *cap, Item it) { t->item = more(t->item, t->count, cap, sizeof *t->item); t->item[t->count++] = it; return &t->item[t->count - 1]; }
static int choice_height(const char *s)
{
    int n = 0, it = 0, len = strlen(s), w = W - 2 * MARGIN - 2 * PAD - u(30);
    while (len > 0) { int k = lay(s, len, w, &it, 0, 0, 0, 0); s += k; len -= k; n++; }
    return (n ? n : 1) * body_h() + u(44);
}
static int is_echo(const char *text, const char *pick) { size_t n = strlen(pick); return n && !strncmp(text, pick, n); }

static void lay_turn(Turn *t)
{
    int cap = 0, w = W - 2 * MARGIN, h = body_h(), it = 0;
    free(t->item); t->item = NULL; t->count = 0;
    if (t->pick && !is_echo(t->text, t->pick)) {
        const char *s = t->pick; int len = strlen(s);
        while (len > 0) { int was = it, k = lay(s, len, w - u(56), &it, 0, 0, 0, 0); add_item(t, &cap, (Item){ I_PICK, h, s == t->pick, s, k, was }); s += k; len -= k; }
        add_item(t, &cap, (Item){ I_GAP, u(14), 0, 0, 0, 0 });
    }
    int first = 1; it = 0;
    for (const char *s = t->text; *s;) {
        int len = strcspn(s, "\n");
        if (len && strspn(s, " ") < (size_t)len) {
            if (!first) add_item(t, &cap, (Item){ I_GAP, u(SIZES[size]) / 2, 0, 0, 0, 0 });
            first = 0;
            for (const char *p = s; p < s + len;) { int was = it, k = lay(p, s + len - p, w, &it, 0, 0, 0, 0); add_item(t, &cap, (Item){ I_LINE, h, 0, p, k, was }); p += k; }
        }
        s += len; if (*s) s++;
    }
    t->body = t->count; t->reserve = 0;
    if (t->live) {
        int n = ink_choice_count(story);
        add_item(t, &cap, (Item){ I_GAP, u(44), 0, 0, 0, 0 });
        if (!n) add_item(t, &cap, (Item){ I_END, u(520), 0, 0, 0, 0 });
        for (int i = 0; i < n; i++) {
            add_item(t, &cap, (Item){ I_CHOICE, choice_height(ink_choice(story, i)), i, ink_choice(story, i), 0, 0 });
            add_item(t, &cap, (Item){ I_GAP, u(20), 0, 0, 0, 0 });
        }
        for (int i = t->body; i < t->count; i++) t->reserve += t->item[i].h;
    }
}
static void new_page(int turn, int item) { pages = more(pages, page_count, &page_cap, sizeof *pages); pages[page_count++] = (Spot){ turn, item }; }

/* Новий уривок іде під попереднім, якщо вміщується разом із кнопками; інакше з нової сторінки. */
static void lay_pages(void)
{
    int room = BOTTOM - TOP, y = 0;
    page_count = 0; new_page(0, 0);
    for (int i = 0; i < turn_count; i++) {
        Turn *t = &turns[i]; int body = 0, gap = y ? u(44) : 0;
        for (int k = 0; k < t->body; k++) body += t->item[k].h;
        if (y && y + gap + body + t->reserve > room) { new_page(i, 0); y = 0; gap = 0; }
        t->page = page_count - 1; y += gap;
        for (int k = 0; k < (t->live ? t->count : t->body); k++) {
            Item *it = &t->item[k];
            int block = k == t->body && t->reserve <= room ? t->reserve : it->h;   /* кнопки тримаються разом */
            if (y && y + block > room && !(it->kind == I_GAP && k != t->body)) { new_page(i, k); y = 0; }
            if (y || it->kind != I_GAP) y += it->h;
        }
    }
}
static void layout(void) { for (int i = 0; i < turn_count; i++) if (!turns[i].item) lay_turn(&turns[i]); lay_pages(); }

/* ---- перебіг історії ---- */

static void clear_turns(void)
{
    for (int i = 0; i < turn_count; i++) { free(turns[i].text); free(turns[i].pick); free(turns[i].item); }
    turn_count = 0;
}
static void add_turn(const char *pick)
{
    turns = more(turns, turn_count, &turn_cap, sizeof *turns);
    if (turn_count) { Turn *p = &turns[turn_count - 1]; p->live = 0; p->count = p->body; }   /* місце під кнопки лишається зарезервованим */
    Turn *t = &turns[turn_count++]; memset(t, 0, sizeof *t);
    t->pick = pick ? strdup(pick) : NULL;
    const char *s = ink_continue(story);
    if (*ink_error(story)) { t->text = malloc(strlen(s) + 500); sprintf(t->text, "%s\n%s", s, ink_error(story)); }
    else t->text = strdup(s);
    t->live = 1; lay_turn(t);
}
/* Проходить історію від початку за списком path. Повертає, скільки кроків справді вийшло. */
static int replay(void)
{
    int i = 0;
    clear_turns(); ink_restart(story, seed); add_turn(NULL);
    for (; i < path_len && path[i] < ink_choice_count(story); i++) {
        char *pick = strdup(ink_choice(story, path[i]));
        int ok = ink_choose(story, path[i]); if (ok) add_turn(pick);
        free(pick); if (!ok) break;
    }
    layout(); page = turns[turn_count - 1].page;
    return i;
}
static void check_ending(void)
{
    int e = ink_ending(story);
    if (ink_choice_count(story) || e < 0 || e > 255 || (ends_found[e / 32] >> e % 32 & 1)) return;
    ends_found[e / 32] |= 1u << e % 32; list[cur].found++; save_seen();
}
static void choose(int i)
{
    if (i >= ink_choice_count(story)) return;
    unsigned id = ink_choice_id(story, i); char *pick = strdup(ink_choice(story, i));
    if (ink_choose(story, i)) {
        path = more(path, path_len, &path_cap, 1); path[path_len++] = i;
        add_turn(pick);
        if (!is_seen(id)) { seen = more(seen, seen_count, &seen_cap, sizeof *seen); seen[seen_count++] = id; save_seen(); }
        layout(); page = turns[turn_count - 1].page; list[cur].turns = path_len;
        check_ending(); save_story();
    }
    free(pick);
}
static void restart(void) { seed = (int)(time(NULL) & 0xffffff) + 1; path_len = 0; replay(); list[cur].turns = 0; save_story(); }

static int by_title(const void *a, const void *b) { return strcoll(((const Entry *)a)->title, ((const Entry *)b)->title); }
static Story *open_entry(Entry *e)
{
    char *b = NULL; Story *s;
    if (*e->path) { b = read_file(e->path); if (!b) { snprintf(e->bad, sizeof e->bad, "Не вдалося прочитати файл"); return NULL; } }
    e->bad[0] = 0; s = ink_open(b ? b : BUILTIN, e->bad, sizeof e->bad); free(b);
    return s;
}
static void describe(Entry *e)
{
    Story *s = open_entry(e); if (!s) return;
    const char *t = ink_tag(s, "title"), *a = ink_tag(s, "author"), *d = ink_tag(s, "about");
    if (t) snprintf(e->title, sizeof e->title, "%s", t);
    if (a) snprintf(e->author, sizeof e->author, "%s", a);
    if (d) e->about = strdup(d);
    e->total = ink_ending_count(s); e->found = load_seen(e->key); e->turns = load_save(e->key, ink_hash(s), 0);
    ink_close(s);
}
static void read_list(void)
{
    int cap = 0; DIR *d; struct dirent *f;
    for (int i = 0; i < list_count; i++) free(list[i].about);
    free(list); list = NULL; list_count = 0;
    list = more(list, 0, &cap, sizeof *list); memset(&list[0], 0, sizeof *list); strcpy(list[0].key, "the-intercept"); strcpy(list[0].title, "Перехоплення"); list_count = 1;
    char dir[400]; snprintf(dir, sizeof dir, "%s", path_of("/Prygody", "", ""));
    if ((d = opendir(dir))) {
        while ((f = readdir(d)) && list_count < 200) {
            size_t n = strlen(f->d_name);
            if (f->d_name[0] == '.' || n < 6 || strcasecmp(f->d_name + n - 5, ".json")) continue;
            list = more(list, list_count, &cap, sizeof *list); Entry *e = &list[list_count++]; memset(e, 0, sizeof *e);
            unsigned h = 2166136261u; for (const char *c = f->d_name; *c; c++) h = (h ^ (unsigned char)*c) * 16777619u;
            snprintf(e->key, sizeof e->key, "file-%08x", h); snprintf(e->path, sizeof e->path, "%.*s%s", (int)(299 - (n < 299 ? n : 299)), dir, f->d_name);
            snprintf(e->title, sizeof e->title, "%.*s", (int)n - (n > 9 && !strcasecmp(f->d_name + n - 9, ".ink.json") ? 9 : 5), f->d_name);
        }
        closedir(d);
    }
    for (int i = 0; i < list_count; i++) describe(&list[i]);
    qsort(list + 1, list_count - 1, sizeof *list, by_title);
}
static void close_story(void) { clear_turns(); ink_close(story); story = NULL; cur = -1; path_len = 0; notice[0] = 0; }

static int open_story(int i)
{
    close_story();
    story = open_entry(&list[i]); if (!story) return 0;
    cur = i; load_seen(list[i].key);
    snprintf(last_key, sizeof last_key, "%s", list[i].key); save_settings();
    int had = load_save(list[i].key, ink_hash(story), 1);
    if (had < 0) {
        if (!access(path_of("/system/prygody", list[i].key, ".save"), F_OK)) snprintf(notice, sizeof notice, "Історія змінилася, тож починаємо її спочатку.");
        restart();
    } else {
        int n = replay();
        if (n < path_len) { path_len = n; snprintf(notice, sizeof notice, "Збереження прочитано не до кінця."); }
    }
    screen = S_READ;
    return 1;
}

/* ---- екрани ---- */

static void draw_choice(int x, int y, const Item *t)
{
    int w = W - 2 * x, h = t->h, it = 0, len = strlen(t->s), ty = y + u(22); const char *s = t->s;
    frame(x, y, w, h);
    if (is_seen(ink_choice_id(story, t->arg))) FillArea(x + w - u(36), y + u(18), u(16), u(16), MID);   /* уже обирали колись */
    while (len > 0) { int k = lay(s, len, w - 2 * PAD - u(30), &it, 1, x + PAD, ty, INK); s += k; len -= k; ty += body_h(); }
    hit(x, y, w, h, B_CHOICE + t->arg);
}
static void draw_end(int y)
{
    char b[200]; int m = MARGIN, w = W - 2 * m, h = u(110); Entry *e = &list[cur];
    if (*ink_error(story)) snprintf(b, sizeof b, "Історія зламалася");
    else snprintf(b, sizeof b, "Кінець");
    text(m, y, w, u(90), b, f_big, INK, ALIGN_CENTER);
    if (e->total > 1) { snprintf(b, sizeof b, "Знайдено кінцівок: %d з %d", e->found, e->total); text(m, y + u(96), w, u(56), b, f_text, DARK, ALIGN_CENTER); }
    y += u(170);
    button(m, y, w, h, "Прочитати спочатку", B_RESTART);
    if (path_len) button(m, y + h - 3, w, h, "Повернутися на крок і обрати інше", B_UNDO);
    button(m, y + 2 * (h - 3), w, h, "Інші історії", B_LIST);
}
static void draw_read(void)
{
    char b[80]; int x = MARGIN, y = TOP; Spot from = pages[page], to = page + 1 < page_count ? pages[page + 1] : (Spot){ turn_count, 0 };
    text(x, u(36), W - 2 * x - u(260), u(60), list[cur].title, f_small, MID, ALIGN_LEFT);
    button(W - x - u(230), u(24), u(230), u(84), "Меню", B_MENU);
    for (int i = from.turn; i < turn_count && i <= to.turn; i++) {
        Turn *t = &turns[i]; int k = i == from.turn ? from.item : 0, end = i == to.turn ? to.item : t->live ? t->count : t->body;
        if (i > from.turn && end > 0) y += u(44);
        for (; k < end; k++) {
            Item *q = &t->item[k]; int it = q->italic, color = t->live ? INK : DARK;
            if (y == TOP && q->kind == I_GAP) continue;
            if (q->kind == I_LINE) lay(q->s, q->len, W - 2 * x + u(4), &it, 1, x, y, color);
            if (q->kind == I_PICK) { if (q->arg) FillArea(x, y + body_h() / 2 - u(4), u(32), u(5), DARK); lay(q->s, q->len, W - 2 * x - u(52), &it, 1, x + u(56), y, DARK); }
            if (q->kind == I_CHOICE) draw_choice(x, y, q);
            if (q->kind == I_END) draw_end(y);
            y += q->h;
        }
    }
    if (*notice) text(x, H - u(170), W - 2 * x, u(50), notice, f_small, DARK, ALIGN_CENTER);
    if (page_count > 1) {
        int fy = H - u(110), fh = u(86);
        if (page) button(x, fy, u(300), fh, "Назад", B_PREV);
        if (page + 1 < page_count) button(W - x - u(300), fy, u(300), fh, "Далі", B_NEXT);
        snprintf(b, sizeof b, "%d з %d", page + 1, page_count); text(W / 2 - u(200), fy, u(400), fh, b, f_small, MID, ALIGN_CENTER | VALIGN_MIDDLE);
    }
}
static void draw_menu(void)
{
    int x = u(150), w = W - 2 * x, h = u(124), y = u(400), step = h + u(24); char b[200]; Entry *e = &list[cur];
    text(x, u(120), w, u(100), e->title, f_big, INK, ALIGN_CENTER);
    if (e->total > 1) { snprintf(b, sizeof b, "Кроків: %d. Знайдено кінцівок: %d з %d", path_len, e->found, e->total); text(x, u(236), w, u(60), b, f_text, DARK, ALIGN_CENTER); }
    if (*notice) text(x, u(310), w, u(60), notice, f_small, DARK, ALIGN_CENTER);
    button(x, y, w, h, "Читати далі", B_BACK); y += step;
    if (path_len) { button(x, y, w, h, "Крок назад", B_UNDO); y += step; }
    button(x, y, w, h, notice_kind == B_RESTART ? "Так, почати спочатку" : "Почати спочатку", B_RESTART); y += step;
    button(x, y, (w - u(24)) / 2, h, "Менший текст", B_SMALLER); button(x + (w + u(24)) / 2, y, (w - u(24)) / 2, h, "Більший текст", B_BIGGER); y += step;
    button(x, y, w, h, "Інші історії", B_LIST); y += step;
    button(x, y, w, h, "Як це працює", B_ABOUT); y += step;
    button(x, y, w, h, "Вийти", B_EXIT); y += step;
    text(x, y + u(10), w, body_h() * 2, "Такий розмір матиме текст.", f_body, INK, ALIGN_CENTER);
}
static void draw_about(void)
{
    int x = MARGIN, w = W - 2 * x;
    text(x, u(110), w, u(100), "Як це працює", f_big, INK, ALIGN_LEFT);
    text(x, u(250), w, H - u(480),
        "Читайте й торкайтеся варіанта, який вам ближчий. Від вибору залежить, що буде далі і чим усе скінчиться.\n \n"
        "Сірий квадратик у кутку означає, що цей варіант ви вже колись обирали. Так легше знайти нові гілки.\n \n"
        "Гортати прочитане: кнопки «Назад» і «Далі», клавіші гортання або рух пальцем убік.\n \n"
        "«Крок назад» у меню скасовує останній вибір. Місце зберігається саме, після кожного кроку.\n \n"
        "Нові історії: покладіть файл .json у форматі ink у папку Prygody на рідері. Такий файл створює безплатний редактор Inky (Export to JSON).\n \n"
        "«Перехоплення»: переклад гри The Intercept студії inkle, © 2016 inkle Ltd., ліцензія MIT.", f_text, INK, ALIGN_LEFT);
    button(x, H - u(180), w, u(120), "Назад", B_BACK);
}
#define PER_PAGE 4
static void draw_list(void)
{
    int x = MARGIN, w = W - 2 * x, y = u(260), h = u(350); char b[300];
    text(x, u(100), w - u(300), u(100), "Пригоди", f_big, INK, ALIGN_LEFT);
    button(W - x - u(260), u(96), u(260), u(96), "Вийти", B_EXIT);
    for (int i = list_page * PER_PAGE; i < list_count && i < (list_page + 1) * PER_PAGE; i++, y += h + u(24)) {
        Entry *e = &list[i];
        frame(x, y, w, h); hit(x, y, w, h, B_STORY + i);
        text(x + PAD, y + u(22), w - 2 * PAD, u(66), e->title, f_bold, INK, ALIGN_LEFT);
        if (*e->bad) { text(x + PAD, y + u(100), w - 2 * PAD, u(180), e->bad, f_small, DARK, ALIGN_LEFT); continue; }
        if (e->about || *e->author) text(x + PAD, y + u(92), w - 2 * PAD, u(190), e->about ? e->about : e->author, f_small, DARK, ALIGN_LEFT);
        int n = snprintf(b, sizeof b, "%s", e->turns > 0 ? "Читаєте" : e->found ? "Прочитано" : "Нова");
        if (e->total > 1) snprintf(b + n, sizeof b - n, ". Знайдено кінцівок: %d з %d", e->found, e->total);
        text(x + PAD, y + h - u(66), w - 2 * PAD, u(50), b, f_small, INK, ALIGN_LEFT);
    }
    if (list_page) button(x, H - u(130), u(300), u(100), "Назад", B_LPREV);
    if ((list_page + 1) * PER_PAGE < list_count) button(W - x - u(300), H - u(130), u(300), u(100), "Далі", B_LNEXT);
}

static void redraw(int full)
{
    button_count = 0; ClearScreen();
    if (screen == S_LIST) draw_list(); else if (screen == S_READ) draw_read(); else if (screen == S_MENU) draw_menu(); else draw_about();
    if (full || ++updates >= 20) { updates = 0; FullUpdate(); }        /* прибирає сліди e-ink */
    else PartialUpdate(0, 0, W, H);
}

/* ---- дотики ---- */

static void set_size(int v)
{
    if (v < 0 || v > 4) return;
    size = v; f_body = OpenFont(DEFAULTFONT, u(SIZES[size]), 1); f_ital = OpenFont(DEFAULTFONTI, u(SIZES[size]), 1);
    if (story) { for (int i = 0; i < turn_count; i++) {
            Turn *t = &turns[i]; int r = t->reserve; lay_turn(t); if (!t->live) t->reserve = r; }
        lay_pages(); page = turns[turn_count - 1].page; }
}
static void turn_page(int d) { if (page + d >= 0 && page + d < page_count) { page += d; notice[0] = 0; redraw(0); } }

static void press(int id)
{
    int full = 0, kind = notice_kind; notice_kind = 0;
    if (id != B_RESTART) notice[0] = 0;
    if (id >= B_STORY) { if (!open_story(id - B_STORY)) screen = S_LIST; redraw(1); return; }
    if (id >= B_CHOICE) { int p = page; choose(id - B_CHOICE); redraw(page != p); return; }
    switch (id) {
    case B_MENU: screen = S_MENU; full = 1; break;
    case B_BACK: full = 1; screen = screen == S_ABOUT ? S_MENU : S_READ; break;
    case B_UNDO: if (path_len) { path_len--; replay(); list[cur].turns = path_len; save_story(); } screen = S_READ; full = 1; break;
    case B_RESTART:
        if (screen == S_MENU && path_len && kind != B_RESTART) { notice_kind = B_RESTART; snprintf(notice, sizeof notice, "Місце буде втрачено, знайдені кінцівки лишаться."); break; }
        notice[0] = 0; restart(); screen = S_READ; full = 1; break;
    case B_SMALLER: set_size(size - 1); save_settings(); break;
    case B_BIGGER: set_size(size + 1); save_settings(); break;
    case B_LIST: close_story(); read_list(); list_page = 0; screen = S_LIST; full = 1; break;
    case B_ABOUT: screen = S_ABOUT; full = 1; break;
    case B_EXIT: CloseApp(); return;
    case B_PREV: turn_page(-1); return;
    case B_NEXT: turn_page(1); return;
    case B_LPREV: list_page--; full = 1; break;
    case B_LNEXT: list_page++; full = 1; break;
    }
    redraw(full);
}
static void tap(int x, int y)
{
    for (int i = button_count; i--;) { Button *b = &buttons[i]; if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h) { press(b->id); return; } }
}

static void init(void)
{
    SetPanelType(0); SetOrientation(0);
    W = ScreenWidth(); H = ScreenHeight();
    f_small = OpenFont(DEFAULTFONT, u(36), 1); f_text = OpenFont(DEFAULTFONT, u(44), 1);
    f_bold = OpenFont(DEFAULTFONTB, u(50), 1); f_big = OpenFont(DEFAULTFONTB, u(68), 1);
    load_settings(); set_size(size);
    read_list(); screen = S_LIST;
    for (int i = 0; i < list_count; i++) if (!strcmp(list[i].key, last_key) && list[i].turns > 0) { open_story(i); break; }
}
static int handler(int type, int a, int b)
{
    static int down, dx, dy;                 /* ігнорує відпускання пальця, що запустив програму */
    switch (type) {
    case EVT_INIT: init(); break;
    case EVT_SHOW: redraw(1); break;
    case EVT_POINTERDOWN: down = 1; dx = a; dy = b; return 1;
    case EVT_POINTERCANCEL: down = 0; return 1;
    case EVT_POINTERUP:
        if (!down) return 1;
        down = 0;
        if (abs(a - dx) > W / 7 && abs(a - dx) > 2 * abs(b - dy)) { if (screen == S_READ) turn_page(a < dx ? 1 : -1); }
        else tap(a, b);
        return 1;
    case EVT_KEYPRESS:
        if (a == IV_KEY_HOME) { CloseApp(); return 1; }
        if (a == IV_KEY_BACK || a == IV_KEY_MENU) { if (screen == S_LIST) { if (a == IV_KEY_BACK) CloseApp(); } else press(screen == S_READ ? B_MENU : B_BACK); return 1; }
        if (screen == S_READ && (a == IV_KEY_NEXT || a == IV_KEY_PREV)) { turn_page(a == IV_KEY_NEXT ? 1 : -1); return 1; }
        break;
    }
    return 0;
}
int main(void) { OpenScreen(); InkViewMain(handler); return 0; }
