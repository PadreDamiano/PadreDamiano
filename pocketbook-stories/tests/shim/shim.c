/* Віртуальний PocketBook 1404x1872. Команди зі stdin:
   press ТЕКСТ | cell E5 | see ТЕКСТ | nosee ТЕКСТ | idle | shot файл.pgm | key N | quit | swipe ПІКСЕЛІ | monkey КІЛЬКІСТЬ ЗЕРНО */
#include "inkview.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#define SW 1404
#define SH 1872
struct ifont_s { FT_Face face; int size; };
static unsigned char fb[SH][SW], shown[SH][SW];
static FT_Library lib; static const ifont *font; static int ink, closing, line_no, bad;
static iv_timerproc timer;
static struct { char s[600]; int x, y; } items[1024]; static int nitems;

void OpenScreen() { FT_Init_FreeType(&lib); }
int ScreenWidth() { return SW; } int ScreenHeight() { return SH; }
void SetOrientation(int n) {} void SetPanelType(int t) {} void iv_sleepmode(int on) {}
static int run_y;
void ClearScreen() { memset(fb, 255, sizeof fb); nitems = 0; run_y = -1; }
void DrawPixel(int x, int y, int c) { if (x >= 0 && y >= 0 && x < SW && y < SH) fb[y][x] = c; }
void FillArea(int x, int y, int w, int h, int c) { for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) DrawPixel(i, j, c); }
void FullUpdate() { memcpy(shown, fb, sizeof fb); } void PartialUpdate(int x, int y, int w, int h) { FullUpdate(); }
int iv_mkdir(const char *p, mode_t m) { char t[400]; snprintf(t, sizeof t, "%s", p); for (char *c = t + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(t, m); *c = '/'; } return mkdir(t, m); }
void SetWeakTimer(const char *n, iv_timerproc p, int ms) { timer = p; } void ClearTimer(iv_timerproc p) { if (timer == p) timer = NULL; }
void CloseApp() { closing = 1; }
void SetFont(const ifont *f, int c) { font = f; ink = c; }
ifont *OpenFont(const char *name, int size, int aa) {
    char p[200]; ifont *f = malloc(sizeof *f); snprintf(p, sizeof p, "/usr/share/fonts/truetype/dejavu/%s.ttf", name);
    if (FT_New_Face(lib, p, 0, &f->face)) { fprintf(stderr, "font %s\n", p); exit(2); }
    FT_Set_Pixel_Sizes(f->face, 0, size); f->size = size; return f; }
static unsigned next(const char **s) { const unsigned char *p = (const void *)*s; unsigned c = *p++; int n = c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (n) { c &= n == 2 ? 15 : 31; while (n--) c = c << 6 | (*p++ & 63); } *s = (const char *)p; return c; }
static int width(const char *s, const char *e) { int w = 0; while (s < e) { FT_Load_Char(font->face, next(&s), FT_LOAD_DEFAULT); w += font->face->glyph->advance.x >> 6; } return w; }
static void line(int x, int y, const char *s, const char *e) { while (s < e) {
    FT_GlyphSlot g = font->face->glyph; FT_Load_Char(font->face, next(&s), FT_LOAD_RENDER);
    for (unsigned j = 0; j < g->bitmap.rows; j++) for (unsigned i = 0; i < g->bitmap.width; i++) {
        int a = g->bitmap.buffer[j * g->bitmap.pitch + i], px = x + g->bitmap_left + i, py = y + font->size - g->bitmap_top + j;
        if (a && px >= 0 && py >= 0 && px < SW && py < SH) fb[py][px] = (fb[py][px] * (255 - a) + (ink & 255) * a) / 255; }
    x += g->advance.x >> 6; } }
char *DrawTextRect(int x, int y, int w, int h, const char *s, int flags) {
    const char *b[40], *e[40]; int n = 0, lh = font->size * 13 / 10; const char *p = s;
    while (*p && n < 40) { const char *q = p, *cut = NULL;
        for (;;) { const char *t = q; while (*t && *t != ' ' && *t != '\n') t++;
            if (width(p, t) > w && cut) { break; } cut = t; q = t; if (!*t || *t == '\n') break; q = t + 1; }
        if (width(p, cut) > w) { printf("OVERFLOW width: %s\n", s); bad++; }
        b[n] = p; e[n++] = cut; p = *cut ? cut + 1 : cut; }
    if (n * lh > h + lh / 4) { printf("OVERFLOW height %d>%d: %s\n", n * lh, h, s); bad++; }
    int ty = flags & VALIGN_MIDDLE ? y + (h - n * lh) / 2 : y;
    for (int i = 0; i < n; i++) { int tw = width(b[i], e[i]); line(flags & ALIGN_CENTER ? x + (w - tw) / 2 : flags & ALIGN_RIGHT ? x + w - tw : x, ty + i * lh, b[i], e[i]); }
    if (*s && nitems < 1024) { snprintf(items[nitems].s, 600, "%s", s); items[nitems].x = x + w / 2; items[nitems++].y = y + h / 2; }
    return NULL; }
int StringWidth(const char *s) { return width(s, s + strlen(s)); }
static int run_y = -1, run_end, run_x;   /* слова одного рядка складаються в один напис */
void DrawString(int x, int y, const char *s) { int w = StringWidth(s); if (x < 0 || x + w > SW || y < 0 || y + font->size > SH) { printf("OVERFLOW: %s\n", s); bad++; }
    line(x, y, s, s + strlen(s));
    if (nitems && y == run_y && x >= run_end - 1 && x < run_end + font->size) { char *t = items[nitems - 1].s; snprintf(t + strlen(t), 600 - strlen(t), "%s%s", x > run_end + 1 ? " " : "", s); items[nitems - 1].x = (run_x + x + w) / 2; }
    else if (nitems < 1024) { snprintf(items[nitems].s, 600, "%s", s); items[nitems].x = x + w / 2; items[nitems++].y = y + font->size / 2; run_y = y; run_x = x; }
    run_end = x + w; }
static int find(const char *s, int exact) { for (int k = 0; k < 2 - exact; k++) for (int i = nitems; i--;) if (!k ? !strcmp(items[i].s, s) : !!strstr(items[i].s, s)) return i;
    return -1; }
static void fail(const char *w, const char *s) { bad++; printf("FAIL рядок %d: %s '%s'. На екрані:\n", line_no, w, s); for (int i = 0; i < nitems; i++) if (strlen(items[i].s) > 3) printf("   %s\n", items[i].s); }
void InkViewMain(iv_handler h) {
    char l[700]; h(EVT_INIT, 0, 0); h(EVT_SHOW, 0, 0);
    while (!closing && fgets(l, sizeof l, stdin)) { line_no++; l[strcspn(l, "\n")] = 0;
        char *a = strchr(l, ' '); if (a) *a++ = 0; else a = "";
        if (!*l || *l == '#') continue;
        if (!strcmp(l, "press")) { int i = find(a, 0); if (i < 0) fail("press", a); else { h(EVT_POINTERDOWN, items[i].x, items[i].y); h(EVT_POINTERUP, items[i].x, items[i].y); } }
        else if (!strcmp(l, "cell")) { char c[2] = { a[0], 0 }; int i = find(c, 1), j = -1; for (int k = 0; k < nitems; k++) if (!strcmp(items[k].s, a + 1) && items[k].x < SW / 5) j = k;
            if (i < 0 || j < 0) fail("cell", a); else { int x = items[i].x, y = items[j].y; h(EVT_POINTERDOWN, x, y); h(EVT_POINTERUP, x, y); } }
        else if (!strcmp(l, "see")) { if (find(a, 0) < 0) fail("see", a); }
        else if (!strcmp(l, "nosee")) { if (find(a, 0) >= 0) fail("nosee", a); }
        else if (!strcmp(l, "idle")) { for (int k = 0; timer; k++) { iv_timerproc p = timer; timer = NULL; usleep(20000); p(); if (k > 4000) { fail("idle", "timeout"); break; } } }
        else if (!strcmp(l, "swipe")) { int d = atoi(a); h(EVT_POINTERDOWN, SW / 2, SH / 2); h(EVT_POINTERUP, SW / 2 + d, SH / 2); }
        else if (!strcmp(l, "monkey")) { int n, z = 1; sscanf(a, "%d %d", &n, &z); srand(z);
            while (n-- && nitems) { int i = rand() % nitems; if (!strcmp(items[i].s, "Вийти")) continue; int x = items[i].x, y = items[i].y; h(EVT_POINTERDOWN, x, y); h(EVT_POINTERUP, x, y); } }
        else if (!strcmp(l, "key")) h(EVT_KEYPRESS, atoi(a), 0);
        else if (!strcmp(l, "shot")) { FILE *f = fopen(a, "wb"); fprintf(f, "P5\n%d %d\n255\n", SW, SH); fwrite(shown, 1, sizeof shown, f); fclose(f); }
        else if (!strcmp(l, "quit")) break; else fail("command", l); }
    h(EVT_EXIT, 0, 0); printf("екран: %d рядків, помилок: %d\n", line_no, bad); exit(bad != 0); }
