/* Відтворює поведінку офіційного рушія ink (Story.cs, StoryState.cs, CallStack.cs), див. tests/fuzz.js. */
#include "ink.h"
#include <ctype.h>
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- пам'ять: усе живе до закриття (файл) або до перезапуску (хід гри) ---- */

typedef struct Block { struct Block *next; size_t used, size; } Block;
typedef struct { Block *top; } Arena;
static void *grab(Arena *a, size_t n)
{
    n = (n + 15) & ~(size_t)15;
    if (!a->top || a->top->used + n > a->top->size) {
        size_t size = n > 60000 ? n : 60000;
        Block *b = malloc(sizeof(Block) + 16 + size);
        if (!b) abort();
        b->next = a->top; b->used = 0; b->size = size; a->top = b;
    }
    void *p = (char *)a->top + ((sizeof(Block) + 15) & ~(size_t)15) + a->top->used;
    a->top->used += n;
    return memset(p, 0, n);
}
static void drop(Arena *a) { while (a->top) { Block *b = a->top; a->top = b->next; free(b); } }

/* ---- об'єкти історії ---- */

typedef enum { O_BOX, O_TEXT, O_INT, O_FLOAT, O_BOOL, O_GLUE, O_CMD, O_NATIVE, O_DIVERT, O_TARGET, O_VARPTR,
    O_VAR, O_COUNT, O_ASSIGN, O_CHOICE, O_VOID, O_TAG } Type;
typedef enum { C_EV, C_OUT, C_EVEND, C_DUP, C_POP, C_RET, C_TUNRET, C_STR, C_STREND, C_NOP, C_CHOICECNT, C_TURN, C_TURNS,
    C_READC, C_RND, C_SRND, C_VISIT, C_SEQ, C_THREAD, C_DONE, C_END, C_TAGON, C_TAGOFF, C_LISTINT, C_RANGE, C_LRND } Cmd;
static const char *CMDS[] = { "ev", "out", "/ev", "du", "pop", "~ret", "->->", "str", "/str", "nop", "choiceCnt", "turn", "turns",
    "readc", "rnd", "srnd", "visit", "seq", "thread", "done", "end", "#", "/#", "listInt", "range", "lrnd", 0 };
typedef enum { N_ADD, N_SUB, N_DIV, N_MUL, N_MOD, N_NEG, N_EQ, N_GT, N_LT, N_GE, N_LE, N_NE, N_NOT, N_AND, N_OR, N_MIN, N_MAX,
    N_POW, N_FLOOR, N_CEIL, N_INT, N_FLOAT, N_HAS, N_HASNT } Native;
static const char *NATIVES[] = { "+", "-", "/", "*", "%", "_", "==", ">", "<", ">=", "<=", "!=", "!", "&&", "||", "MIN", "MAX",
    "POW", "FLOOR", "CEILING", "INT", "FLOAT", "?", "!?", 0 };

typedef struct Obj Obj;
struct Obj {
    Type type; Obj *parent; int index;      /* index у parent->item або -1 для названих */
    const char *s;                          /* текст, назва змінної, шлях */
    int n; double f;                        /* число, команда, контекст змінної */
    /* коробка */
    Obj **item; int count; const char *name; int flags;
    struct Named { const char *key; Obj *box; } *named; int named_count;
    int visits, turn;                       /* лічильники відвідувань */
    /* перехід і вибір */
    char by_var, cond, push, fresh, global; /* push: 0 ні, 1 тунель, 2 функція */
};
typedef struct { Obj *box; int i; } Ptr;    /* i == -1: сама коробка */

typedef struct Temp { const char *name; Obj *v; struct Temp *next; } Temp;
typedef struct { Ptr at; char in_expr, type; int out_start; Temp *temps; } Frame;
#define DEPTH 200
typedef struct { Frame *f; int n; Ptr prev; } Thread;
typedef struct { const char *text; Obj *target; Thread thread; int hidden; } Choice;
#define MAXC 64

struct Story {
    Arena file, run; const char *p; char err[200]; jmp_buf fail; unsigned hash;
    Obj *root; Obj *ends[256]; int end_count;
    const char *tags[32]; int tag_count;
    /* стан */
    Thread *th; int tn;
    Ptr diverted; Obj **ev; int en, ecap; Obj **out; int on, ocap;
    Temp *globals; Choice ch[MAXC]; int cn; int turn, seed, prev_random, safe_exit, ending, ending_new;
    long steps; char *text;
};

static void die(Story *s, const char *fmt, ...)
{
    va_list a; va_start(a, fmt); vsnprintf(s->err, sizeof s->err, fmt, a); va_end(a);
    longjmp(s->fail, 1);
}

/* ---- JSON ---- */

static void ws(Story *s) { while (*s->p == ' ' || *s->p == '\n' || *s->p == '\r' || *s->p == '\t') s->p++; }
static void need(Story *s, char c) { ws(s); if (*s->p != c) die(s, "Файл пошкоджено: очікувався символ «%c»", c); s->p++; }
static int hex4(Story *s)
{
    int v = 0;
    for (int i = 0; i < 4; i++) {
        int c = tolower((unsigned char)*s->p++);
        if (!isxdigit(c)) die(s, "Файл пошкоджено: хибний символ у тексті");
        v = v * 16 + (c > '9' ? c - 'a' + 10 : c - '0');
    }
    return v;
}
static char *str(Story *s)
{
    need(s, '"');
    const char *e = s->p; while (*e && *e != '"') e += *e == '\\' && e[1] ? 2 : 1;
    if (!*e) die(s, "Файл обірвано");
    char *r = grab(&s->file, e - s->p + 1), *w = r;
    while (*s->p != '"') {
        if (!*s->p) die(s, "Файл обірвано");
        if (*s->p != '\\') { *w++ = *s->p++; continue; }
        s->p++;
        char c = *s->p++;
        if (c == 'n') *w++ = '\n'; else if (c == 't') *w++ = '\t'; else if (c == 'r') *w++ = '\r';
        else if (c == 'b' || c == 'f') ; else if (c == 'u') {
            unsigned v = hex4(s);
            if (v >= 0xd800 && v < 0xdc00 && s->p[0] == '\\' && s->p[1] == 'u') { s->p += 2; v = 0x10000 + ((v - 0xd800) << 10) + (hex4(s) - 0xdc00); }
            if (v < 0x80) *w++ = v; else if (v < 0x800) { *w++ = 0xc0 | v >> 6; *w++ = 0x80 | (v & 63); }
            else if (v < 0x10000) { *w++ = 0xe0 | v >> 12; *w++ = 0x80 | (v >> 6 & 63); *w++ = 0x80 | (v & 63); }
            else { *w++ = 0xf0 | v >> 18; *w++ = 0x80 | (v >> 12 & 63); *w++ = 0x80 | (v >> 6 & 63); *w++ = 0x80 | (v & 63); }
        } else *w++ = c;
    }
    s->p++;
    return r;
}
static void mix(Story *s, const char *t) { do s->hash = (s->hash ^ (unsigned char)*t) * 16777619u; while (*t++); }

static Obj *obj(Arena *a, Type t) { Obj *o = grab(a, sizeof *o); o->type = t; o->index = -1; return o; }
static int lookup(const char **t, const char *s) { for (int i = 0; t[i]; i++) if (!strcmp(t[i], s)) return i; return -1; }

static Obj *token(Story *s, const char *t)
{
    Obj *o; int k;
    if (t[0] == '^') { mix(s, "^"); o = obj(&s->file, O_TEXT); o->s = t + 1; return o; }
    mix(s, t);
    if (!strcmp(t, "\n")) { o = obj(&s->file, O_TEXT); o->s = "\n"; return o; }
    if (!strcmp(t, "<>")) return obj(&s->file, O_GLUE);
    if (!strcmp(t, "void")) return obj(&s->file, O_VOID);
    if ((k = lookup(CMDS, t)) >= 0) {
        if (k >= C_LISTINT) die(s, "Ця історія використовує списки (LIST), вони поки не підтримуються");
        o = obj(&s->file, O_CMD); o->n = k;
        if (k == C_END && s->end_count < 256) s->ends[s->end_count++] = o;
        return o;
    }
    if ((k = lookup(NATIVES, t)) >= 0) { o = obj(&s->file, O_NATIVE); o->n = k; return o; }
    die(s, "Невідома команда «%.40s»: файл створено новішою версією ink?", t);
    return NULL;
}

static Obj *value(Story *s);
static void skip(Story *s)
{
    int d = 0;
    ws(s);
    do {
        if (*s->p == '"') { s->p++; while (*s->p && *s->p != '"') s->p += *s->p == '\\' && s->p[1] ? 2 : 1; if (*s->p) s->p++; continue; }
        if (!*s->p) die(s, "Файл обірвано");
        if (!d && strchr(",]}", *s->p)) return;
        if (*s->p == '{' || *s->p == '[') d++;
        if (*s->p == '}' || *s->p == ']') { d--; s->p++; if (!d) return; continue; }
        s->p++;
    } while (1);
}

static Obj *number(Story *s)
{
    char *e; const char *b = s->p; double v = strtod(b, &e); int real = 0; Obj *o;
    if (e == b) die(s, *b ? "Файл пошкоджено біля «%.20s»" : "Файл пошкоджено: він обривається посередині", b);
    for (const char *c = b; c < e; c++) if (*c == '.' || *c == 'e' || *c == 'E') real = 1;
    char t[40]; snprintf(t, sizeof t, "%.*s", (int)(e - b), b); mix(s, t);
    s->p = e; o = obj(&s->file, real ? O_FLOAT : O_INT); o->n = (int)v; o->f = v;
    return o;
}

/* Останній елемент масиву: назви й прапорці коробки. */
static void finish_box(Story *s, Obj *box)
{
    struct Named tmp[512]; int n = 0;
    need(s, '{'); ws(s);
    while (*s->p != '}') {
        char *k = str(s); mix(s, k); need(s, ':'); ws(s);
        if (!strcmp(k, "#f")) box->flags = number(s)->n;
        else if (!strcmp(k, "#n")) { box->name = str(s); mix(s, box->name); }
        else {
            Obj *o = value(s);
            if (o->type != O_BOX) die(s, "Файл пошкоджено: «%.40s» не розділ", k);
            o->parent = box; o->name = k;
            if (n == 512) die(s, "Забагато розділів в одному місці");
            tmp[n].key = k; tmp[n++].box = o;
        }
        ws(s); if (*s->p == ',') { s->p++; ws(s); }
    }
    s->p++;
    box->named = grab(&s->file, n * sizeof *tmp + 1); memcpy(box->named, tmp, n * sizeof *tmp); box->named_count = n;
}

static Obj *box(Story *s)
{
    Obj *b = obj(&s->file, O_BOX), **v = NULL; int n = 0, cap = 0;
    need(s, '['); mix(s, "[");
    for (;;) {
        ws(s);
        /* останнім завжди йде null або об'єкт із назвами; відрізнити його можна лише за тим, що далі «]» */
        const char *save = s->p;
        if (*save == 'n' || *save == '{') {
            unsigned h = s->hash; int ec = s->end_count;
            skip(s); ws(s);
            int last = *s->p == ']';
            s->p = save; s->hash = h; s->end_count = ec;
            if (last) {
                if (*save == 'n') s->p += 4; else finish_box(s, b);
                need(s, ']'); break;
            }
        }
        if (*s->p == ']') { s->p++; break; }
        if (n == cap) { Obj **w = grab(&s->file, (cap ? cap * 2 : 8) * sizeof *v); if (n) memcpy(w, v, n * sizeof *v); v = w; cap = cap ? cap * 2 : 8; }
        Obj *o = value(s); o->parent = b; o->index = n; v[n++] = o;
        ws(s); if (*s->p == ',') s->p++;
    }
    b->item = v; b->count = n;
    return b;
}

static Obj *value(Story *s)
{
    ws(s);
    if (*s->p == '[') return box(s);
    if (*s->p == '"') return token(s, str(s));
    if (!strncmp(s->p, "true", 4)) { s->p += 4; mix(s, "t"); Obj *o = obj(&s->file, O_BOOL); o->n = 1; return o; }
    if (!strncmp(s->p, "false", 5)) { s->p += 5; mix(s, "f"); return obj(&s->file, O_BOOL); }
    if (*s->p != '{') return number(s);
    Obj *o = obj(&s->file, O_VOID);
    s->p++; ws(s); mix(s, "{");
    while (*s->p != '}') {
        char *k = str(s); need(s, ':'); ws(s); mix(s, k);
        if (*s->p == '"') {
            char *v = str(s);
            if (strcmp(k, "#")) mix(s, v);
            o->s = v;
            if (!strcmp(k, "->")) o->type = O_DIVERT;
            else if (!strcmp(k, "f()")) { o->type = O_DIVERT; o->push = 2; }
            else if (!strcmp(k, "->t->")) { o->type = O_DIVERT; o->push = 1; }
            else if (!strcmp(k, "x()")) die(s, "Ця історія викликає зовнішню функцію «%.40s», такі не підтримуються", v);
            else if (!strcmp(k, "^->")) o->type = O_TARGET;
            else if (!strcmp(k, "^var")) o->type = O_VARPTR;
            else if (!strcmp(k, "VAR?")) o->type = O_VAR;
            else if (!strcmp(k, "CNT?")) o->type = O_COUNT;
            else if (!strcmp(k, "VAR=")) { o->type = O_ASSIGN; o->global = 1; o->fresh = 1; }
            else if (!strcmp(k, "temp=")) { o->type = O_ASSIGN; o->fresh = 1; }
            else if (!strcmp(k, "*")) o->type = O_CHOICE;
            else if (!strcmp(k, "#")) o->type = O_TAG;
            else die(s, "Невідомий елемент «%.40s»: файл створено новішою версією ink?", k);
        } else if (!strcmp(k, "list")) die(s, "Ця історія використовує списки (LIST), вони поки не підтримуються");
        else {
            Obj *v = value(s);
            if (!strcmp(k, "var")) o->by_var = v->n; else if (!strcmp(k, "c")) o->cond = v->n;
            else if (!strcmp(k, "re")) o->fresh = !v->n; else if (!strcmp(k, "ci")) o->n = v->n;
            else if (!strcmp(k, "flg")) o->flags = v->n;
        }
        ws(s); if (*s->p == ',') { s->p++; ws(s); }
    }
    s->p++;
    return o;
}

/* ---- шляхи ---- */

static Obj *child(Obj *b, const char *k, int len)
{
    if (len && (int)strspn(k, "0123456789") >= len) { int i = atoi(k); return i < b->count ? b->item[i] : NULL; }
    for (int i = 0; i < b->named_count; i++) if ((int)strlen(b->named[i].key) == len && !memcmp(b->named[i].key, k, len)) return b->named[i].box;
    for (int i = 0; i < b->count; i++) if (b->item[i]->type == O_BOX && b->item[i]->name && (int)strlen(b->item[i]->name) == len && !memcmp(b->item[i]->name, k, len)) return b->item[i];
    return NULL;
}
static Ptr find(Story *s, Obj *from, const char *path)
{
    Obj *cur = s->root; const char *p = path; Ptr r = { 0, -1 };
    if (*p == '.') {                         /* відносний: перше «^» означає коробку, де лежить сам об'єкт */
        p++; cur = from;
        if (from->type != O_BOX) { cur = from->parent; if (*p == '^') p += p[1] == '.' ? 2 : 1; }
    }
    while (*p) {
        int len = strcspn(p, "."); int digits = (int)strspn(p, "0123456789") == len, last = !p[len];
        if (cur->type != O_BOX) die(s, "Хибний шлях «%.60s»", path);
        if (last && digits) { r.box = cur; r.i = atoi(p); return r; }
        cur = len == 1 && *p == '^' ? cur->parent : child(cur, p, len);
        if (!cur) die(s, "Хибний шлях «%.60s»", path);
        p += len + !last;
    }
    if (cur->type != O_BOX) { r.box = cur->parent; r.i = cur->index; } else r.box = cur;
    return r;
}
static Obj *at(Ptr p)
{
    if (!p.box) return NULL;
    if (p.i < 0 || !p.box->count) return p.box;
    return p.i < p.box->count ? p.box->item[p.i] : NULL;
}
static Obj *box_at(Story *s, Obj *from, const char *path) { Obj *o = at(find(s, from, path)); while (o && o->type != O_BOX) o = o->parent; return o; }

/* ---- стек викликів ---- */

static Thread *cur(Story *s) { return &s->th[s->tn - 1]; }
static Frame *top(Story *s) { Thread *t = cur(s); return &t->f[t->n - 1]; }
static Thread fork_thread(Story *s, const Thread *t)
{
    Thread r = *t;
    r.f = grab(&s->run, DEPTH / 8 * sizeof(Frame) > t->n * sizeof(Frame) ? DEPTH / 8 * sizeof(Frame) : t->n * sizeof(Frame));
    memcpy(r.f, t->f, t->n * sizeof(Frame));
    for (int i = 0; i < t->n; i++) {         /* тимчасові змінні в кожної гілки свої */
        Temp **w = &r.f[i].temps;
        for (Temp *q = t->f[i].temps; q; q = q->next) { *w = grab(&s->run, sizeof(Temp)); **w = *q; w = &(*w)->next; }
        *w = NULL;
    }
    return r;
}
static void push_frame(Story *s, int type, int out_start)
{
    Thread *t = cur(s);
    if (t->n >= DEPTH) die(s, "Історія зациклилася: забагато вкладених викликів");
    if (t->n % (DEPTH / 8) == 0) { Frame *f = grab(&s->run, (t->n + DEPTH / 8) * sizeof *f); memcpy(f, t->f, t->n * sizeof *f); t->f = f; }
    Frame *f = &t->f[t->n]; *f = (Frame){ t->f[t->n - 1].at, 0, type, out_start, NULL }; t->n++;
}
static void one_thread(Story *s, Thread t) { s->th[0] = t; s->tn = 1; }
static void reset_stack(Story *s)
{
    Thread t = { grab(&s->run, DEPTH / 8 * sizeof(Frame)), 1, { 0, -1 } };
    t.f[0].type = 1; one_thread(s, t);
}
static void pop_thread(Story *s) { s->tn--; }

/* ---- значення ---- */

static Obj *num(Story *s, int n) { Obj *o = obj(&s->run, O_INT); o->n = n; o->f = n; return o; }
static Obj *boolean(Story *s, int n) { Obj *o = obj(&s->run, O_BOOL); o->n = !!n; o->f = !!n; return o; }
static Obj *real(Story *s, double f) { Obj *o = obj(&s->run, O_FLOAT); o->f = (float)f; o->n = (int)f; return o; }
static Obj *text_obj(Story *s, const char *t, int len) { Obj *o = obj(&s->run, O_TEXT); char *c = grab(&s->run, len + 1); memcpy(c, t, len); o->s = c; return o; }
static void push(Story *s, Obj *o)
{
    if (s->en == s->ecap) { s->ecap = s->ecap ? s->ecap * 2 : 64; s->ev = realloc(s->ev, s->ecap * sizeof *s->ev); if (!s->ev) abort(); }
    s->ev[s->en++] = o;
}
static Obj *pop(Story *s) { if (!s->en) die(s, "Помилка в історії: бракує значення"); return s->ev[--s->en]; }
static double fnum(const Obj *o) { return o->type == O_FLOAT ? o->f : o->type == O_TEXT ? strtod(o->s, NULL) : o->n; }
static const char *show(Story *s, const Obj *o)
{
    char b[64];
    switch (o->type) {
    case O_TEXT: return o->s;
    case O_INT: snprintf(b, sizeof b, "%d", o->n); break;
    case O_BOOL: return o->n ? "true" : "false";
    case O_FLOAT: for (int d = 1; d < 10; d++) { snprintf(b, sizeof b, "%.*g", d, o->f); if ((float)strtod(b, NULL) == (float)o->f) break; } break;
    case O_VOID: return "";
    default: return o->s ? o->s : "";
    }
    return text_obj(s, b, strlen(b))->s;
}
static int truthy(Story *s, const Obj *o)
{
    if (o->type == O_INT || o->type == O_BOOL) return o->n != 0;
    if (o->type == O_FLOAT) return o->f != 0;
    if (o->type == O_TEXT) return !!*o->s;
    die(s, "Помилка в історії: умова не є числом"); return 0;
}

static Temp *temp_find(Temp *t, const char *n) { for (; t; t = t->next) if (!strcmp(t->name, n)) return t; return NULL; }
static void temp_set(Story *s, Temp **l, const char *n, Obj *v)
{
    Temp *t = temp_find(*l, n);
    if (!t) { t = grab(&s->run, sizeof *t); t->name = n; t->next = *l; *l = t; }
    t->v = v;
}
/* ctx: 0 глобальна, -1 невідомо, інакше номер кадру від 1 */
static Obj *raw_var(Story *s, const char *n, int ctx)
{
    Temp *t;
    if (ctx <= 0 && (t = temp_find(s->globals, n))) return t->v;
    if (ctx < 0) ctx = cur(s)->n;
    if (ctx > cur(s)->n || !ctx) return NULL;
    t = temp_find(cur(s)->f[ctx - 1].temps, n);
    return t ? t->v : NULL;
}
static Obj *get_var(Story *s, const char *n)
{
    Obj *v = raw_var(s, n, -1);
    for (int i = 0; v && v->type == O_VARPTR && i < 50; i++) v = raw_var(s, v->s, v->n);
    if (!v) die(s, "Помилка в історії: немає змінної «%.60s»", n);
    return v;
}
static void assign(Story *s, Obj *a, Obj *v)
{
    const char *n = a->s; int ctx = -1, global = a->fresh ? a->global : !!temp_find(s->globals, n);
    if (a->fresh) {
        if (v->type == O_VARPTR) {
            int c = v->n >= 0 ? v->n : temp_find(s->globals, v->s) ? 0 : cur(s)->n;
            Obj *q = raw_var(s, v->s, c);
            if (q && q->type == O_VARPTR) v = q; else { Obj *w = obj(&s->run, O_VARPTR); w->s = v->s; w->n = c; v = w; }
        }
    } else for (int i = 0; i < 50; i++) {
        Obj *q = raw_var(s, n, ctx);
        if (!q || q->type != O_VARPTR) break;
        n = q->s; ctx = q->n; global = !ctx;
    }
    if (global) temp_set(s, &s->globals, n, v);
    else temp_set(s, &cur(s)->f[(ctx < 1 ? cur(s)->n : ctx) - 1].temps, n, v);
}

/* ---- вихідний текст: пробіли, нові рядки, склеювання <> ---- */

static int is_nl(const Obj *o) { return o->type == O_TEXT && !strcmp(o->s, "\n"); }
static int is_blank(const Obj *o) { return o->type == O_TEXT && !o->s[strspn(o->s, " \t")]; }
static int is_word(const Obj *o) { return o->type == O_TEXT && !is_nl(o) && !is_blank(o); }
static void out_remove(Story *s, int i) { memmove(s->out + i, s->out + i + 1, (s->on - i - 1) * sizeof *s->out); s->on--; }
static void out_add(Story *s, Obj *o)
{
    if (s->on == s->ocap) { s->ocap = s->ocap ? s->ocap * 2 : 256; s->out = realloc(s->out, s->ocap * sizeof *s->out); if (!s->out) abort(); }
    s->out[s->on++] = o;
}
static void out_one(Story *s, Obj *o)
{
    if (o->type == O_GLUE) {
        int from = -1;
        for (int i = s->on - 1; i >= 0; i--) { Obj *q = s->out[i]; if (q->type == O_CMD || is_word(q)) break; if (is_nl(q)) from = i; }
        for (int i = from; i >= 0 && i < s->on;) { if (s->out[i]->type == O_TEXT) out_remove(s, i); else i++; }
    } else if (o->type == O_TEXT) {
        int fn = top(s)->type == 2 ? top(s)->out_start : -1, glue = -1;
        for (int i = s->on - 1; i >= 0; i--) {
            Obj *q = s->out[i];
            if (q->type == O_GLUE) { glue = i; break; }
            if (q->type == O_CMD && q->n == C_STR) { if (i >= fn) fn = -1; break; }
        }
        if (glue >= 0 || fn >= 0) {
            if (is_nl(o)) return;
            if (is_word(o)) {
                if (glue >= 0) for (int i = s->on - 1; i >= 0; i--) { if (s->out[i]->type == O_GLUE) out_remove(s, i); else if (s->out[i]->type == O_CMD) break; }
                if (fn >= 0) for (int i = cur(s)->n - 1; i >= 0 && cur(s)->f[i].type == 2; i--) cur(s)->f[i].out_start = -1;
            }
        } else if (is_nl(o)) {
            int any = 0;
            for (int i = s->on - 1; i >= 0; i--) { Obj *q = s->out[i]; if (q->type == O_CMD) break; if (is_nl(q)) return; if (is_word(q)) break; }
            for (int i = 0; i < s->on; i++) if (s->out[i]->type == O_TEXT) any = 1;
            if (!any) return;
        }
    }
    out_add(s, o);
}
static void out(Story *s, Obj *o)
{
    if (o->type != O_TEXT) { out_one(s, o); return; }
    const char *t = o->s; int len = strlen(t), h1 = -1, h2 = -1, t1 = -1, t2 = -1;
    for (int i = 0; i < len; i++) { if (t[i] == '\n') { if (h1 < 0) h1 = i; h2 = i; } else if (t[i] != ' ' && t[i] != '\t') break; }
    for (int i = len - 1; i >= 0; i--) { if (t[i] == '\n') { if (t2 < 0) t2 = i; t1 = i; } else if (t[i] != ' ' && t[i] != '\t') break; }
    if (h1 < 0 && t2 < 0) { out_one(s, o); return; }
    int a = 0, b = len;
    if (h1 >= 0) { if (h1 > 0) out_one(s, text_obj(s, t, h1)); out_one(s, text_obj(s, "\n", 1)); a = h2 + 1; }
    if (t2 >= 0) b = t1;
    if (b > a) out_one(s, text_obj(s, t + a, b - a));
    if (t2 >= 0 && t1 > h2) { out_one(s, text_obj(s, "\n", 1)); if (t2 < len - 1) out_one(s, text_obj(s, t + t2 + 1, len - t2 - 1)); }
}
static Obj *join(Story *s, int from)         /* текст від from до кінця, без тегів */
{
    size_t n = 0; int tag = 0;
    for (int i = from; i < s->on; i++) if (s->out[i]->type == O_TEXT) n += strlen(s->out[i]->s);
    Obj *o = obj(&s->run, O_TEXT); char *b = grab(&s->run, n + 1), *w = b;
    for (int i = from; i < s->on; i++) {
        Obj *q = s->out[i];
        if (q->type == O_CMD && q->n == C_TAGON) tag = 1; else if (q->type == O_CMD && q->n == C_TAGOFF) tag = 0;
        else if (q->type == O_TEXT && !tag) w = stpcpy(w, q->s);
    }
    o->s = b;
    return o;
}

/* ---- відвідування ---- */

static void visit(Story *s, Obj *b, int at_start)
{
    if ((b->flags & 4) && !at_start) return;
    if (b->flags & 1) b->visits++;
    if (b->flags & 2) b->turn = s->turn + 2;  /* 0 означає «ніколи» */
}
static void visit_changed(Story *s)
{
    Ptr prev = cur(s)->prev, p = top(s)->at;
    if (!p.box || p.i < 0) return;
    Obj *c = at(p); if (!c) return;
    Obj *pa = at(prev); if (prev.box && (!pa || pa->type != O_BOX)) pa = prev.box;
    int all = 1;
    for (Obj *a = c->parent; a; a = a->parent) {
        int was = 0;
        for (Obj *q = prev.box ? pa : NULL; q; q = q->parent) if (q == a) was = 1;
        if (was && !(a->flags & 4)) break;
        int start = a->count > 0 && c == a->item[0] && all;
        if (!start) all = 0;
        visit(s, a, start); c = a;
    }
}
static void go(Story *s, Ptr p, int new_turn)
{
    s->cn = 0;
    if (p.box && p.i < 0) p.i = 0;
    top(s)->at = p;
    if (new_turn) s->turn++;
    visit_changed(s);
}

/* ---- крок ---- */

static void pop_frame(Story *s)
{
    if (top(s)->type == 2) {
        int from = top(s)->out_start < 0 ? 0 : top(s)->out_start;
        for (int i = s->on - 1; i >= from; i--) { Obj *q = s->out[i]; if (q->type == O_CMD) break; if (q->type != O_TEXT) continue; if (is_word(q)) break; out_remove(s, i); }
    }
    cur(s)->n--;
}

static Obj *native(Story *s, int op)
{
    if (op == N_NEG || op == N_NOT || op == N_FLOOR || op == N_CEIL || op == N_INT || op == N_FLOAT) {
        Obj *a = pop(s); int fl = a->type == O_FLOAT;
        switch (op) {
        case N_NEG: return fl ? real(s, -a->f) : num(s, -a->n);
        case N_NOT: return boolean(s, fl ? a->f == 0 : a->type == O_TEXT ? !*a->s : a->n == 0);
        case N_FLOOR: return fl ? real(s, floor(a->f)) : num(s, a->n);
        case N_CEIL: return fl ? real(s, ceil(a->f)) : num(s, a->n);
        case N_INT: return num(s, fl ? (int)a->f : a->n);
        default: return real(s, fnum(a));
        }
    }
    Obj *b = pop(s), *a = pop(s);
    if (a->type == O_VOID || b->type == O_VOID) die(s, "Помилка в історії: функція нічого не повернула");
    if (a->type == O_TARGET || b->type == O_TARGET) {
        int same = a->type == b->type && at(find(s, a, a->s)) == at(find(s, b, b->s));
        if (op == N_EQ) return boolean(s, same);
        if (op == N_NE) return boolean(s, !same);
        die(s, "Помилка в історії: адресу розділу не можна обчислювати");
    }
    if (a->type == O_TEXT || b->type == O_TEXT) {
        const char *x = show(s, a), *y = show(s, b);
        switch (op) {
        case N_ADD: { Obj *o = obj(&s->run, O_TEXT); char *c = grab(&s->run, strlen(x) + strlen(y) + 1); strcpy(stpcpy(c, x), y); o->s = c; return o; }
        case N_EQ: return boolean(s, !strcmp(x, y));
        case N_NE: return boolean(s, strcmp(x, y));
        case N_HAS: return boolean(s, !!strstr(x, y));
        case N_HASNT: return boolean(s, !strstr(x, y));
        }
        die(s, "Помилка в історії: дія «%s» не працює з текстом", NATIVES[op]);
    }
    if (a->type == O_FLOAT || b->type == O_FLOAT) {
        double x = fnum(a), y = fnum(b);
        switch (op) {
        case N_ADD: return real(s, x + y); case N_SUB: return real(s, x - y); case N_MUL: return real(s, x * y);
        case N_DIV: return real(s, x / y); case N_MOD: return real(s, fmod(x, y)); case N_POW: return real(s, pow(x, y));
        case N_MIN: return real(s, x < y ? x : y); case N_MAX: return real(s, x > y ? x : y);
        case N_EQ: return boolean(s, x == y); case N_NE: return boolean(s, x != y); case N_GT: return boolean(s, x > y);
        case N_LT: return boolean(s, x < y); case N_GE: return boolean(s, x >= y); case N_LE: return boolean(s, x <= y);
        case N_AND: return boolean(s, x != 0 && y != 0); case N_OR: return boolean(s, x != 0 || y != 0);
        }
    } else {
        int x = a->n, y = b->n;
        if ((op == N_DIV || op == N_MOD) && !y) die(s, "Помилка в історії: ділення на нуль");
        switch (op) {
        case N_ADD: return num(s, (int)((unsigned)x + y)); case N_SUB: return num(s, (int)((unsigned)x - y));
        case N_MUL: return num(s, (int)((unsigned)x * y));
        case N_DIV: return num(s, y == -1 ? (int)(0u - x) : x / y); case N_MOD: return num(s, y == -1 ? 0 : x % y);
        case N_POW: return real(s, pow(x, y));
        case N_MIN: return num(s, x < y ? x : y); case N_MAX: return num(s, x > y ? x : y);
        case N_EQ: return boolean(s, x == y); case N_NE: return boolean(s, x != y); case N_GT: return boolean(s, x > y);
        case N_LT: return boolean(s, x < y); case N_GE: return boolean(s, x >= y); case N_LE: return boolean(s, x <= y);
        case N_AND: return boolean(s, x && y); case N_OR: return boolean(s, x || y);
        }
    }
    die(s, "Помилка в історії: дія «%s» не працює з числами", NATIVES[op]);
    return NULL;
}

static long long rng_seed(long long v) { v %= 2147483647; return v <= 0 ? v + 2147483646 : v; }
static long long rng(long long *v) { return *v = *v * 48271 % 2147483647; }

static int path_sum(Obj *b)                  /* сума символів шляху, як у ink: від неї залежить перемішування */
{
    int sum = 0;
    for (; b->parent; b = b->parent) {
        char t[16]; const char *k = b->name;
        if (!k) { snprintf(t, sizeof t, "%d", b->index); k = t; }
        while (*k) sum += (unsigned char)*k++;
        if (b->parent->parent) sum += '.';
    }
    return sum;
}

static void command(Story *s, Obj *o)
{
    Frame *f = top(s);
    switch (o->n) {
    case C_EV: f->in_expr = 1; break;
    case C_EVEND: f->in_expr = 0; break;
    case C_OUT: if (s->en) { Obj *v = pop(s); if (v->type != O_VOID) { const char *t = show(s, v); out(s, text_obj(s, t, strlen(t))); } } break;
    case C_DUP: { Obj *v = pop(s); push(s, v); push(s, v); break; }
    case C_POP: pop(s); break;
    case C_RET: case C_TUNRET: {
        Obj *over = NULL; int type = o->n == C_RET ? 2 : 1;
        if (type == 1) { over = pop(s); if (over->type != O_TARGET) over = NULL; }
        if (cur(s)->n < 2 || f->type != type) die(s, "Помилка в історії: повернення без виклику");
        pop_frame(s);
        if (over) s->diverted = find(s, over, over->s);
        break; }
    case C_STR: out(s, o); f->in_expr = 0; break;
    case C_STREND: {
        int i = s->on - 1;
        while (i >= 0 && !(s->out[i]->type == O_CMD && s->out[i]->n == C_STR)) i--;
        if (i < 0) die(s, "Помилка в історії: незавершений текст");
        Obj *v = join(s, i + 1); s->on = i; f->in_expr = 1; push(s, v); break; }
    case C_TAGON: case C_TAGOFF: out_one(s, o); break;
    case C_CHOICECNT: push(s, num(s, s->cn)); break;
    case C_TURN: push(s, num(s, s->turn + 1)); break;
    case C_TURNS: case C_READC: {
        Obj *t = pop(s); if (t->type != O_TARGET) die(s, "Помилка в історії: очікувалася назва розділу");
        Obj *b = box_at(s, t, t->s);
        push(s, num(s, o->n == C_READC ? b->visits : b->turn ? s->turn + 2 - b->turn : -1)); break; }
    case C_RND: {
        Obj *hi = pop(s), *lo = pop(s); long long v = rng_seed((long long)s->seed + s->prev_random), n = rng(&v), range = (long long)hi->n - lo->n + 1;
        if (range <= 0) die(s, "Помилка в історії: хибні межі випадкового числа");
        push(s, num(s, (int)(n % range) + lo->n)); s->prev_random = (int)n; break; }
    case C_SRND: s->seed = pop(s)->n; s->prev_random = 0; push(s, obj(&s->run, O_VOID)); break;
    case C_VISIT: push(s, num(s, f->at.box->visits - 1)); break;
    case C_SEQ: {
        int n = pop(s)->n, count = pop(s)->n; if (n <= 0 || n > 512) die(s, "Помилка в історії: хибне перемішування");
        int loop = count / n, it = count % n, left[512], ln = n;
        long long v = rng_seed((long long)path_sum(f->at.box) + loop + s->seed);
        for (int i = 0; i < n; i++) left[i] = i;
        for (int i = 0; i <= it; i++) {
            int c = rng(&v) % ln, r = left[c]; memmove(left + c, left + c + 1, (ln - c - 1) * sizeof *left); ln--;
            if (i == it) push(s, num(s, r));
        }
        break; }
    case C_DONE: if (s->tn > 1) pop_thread(s); else { s->safe_exit = 1; top(s)->at.box = NULL; } break;
    case C_END:
        for (int i = 0; i < s->end_count; i++) if (s->ends[i] == o) s->ending = i;
        reset_stack(s); s->cn = 0; s->safe_exit = 1; break;
    }
}

static void make_choice(Story *s, Obj *o)
{
    int visible = 1; const char *start = "", *only = "";
    if ((o->flags & 1) && !truthy(s, pop(s))) visible = 0;
    if (o->flags & 4) only = show(s, pop(s));
    if (o->flags & 2) start = show(s, pop(s));
    Obj *target = box_at(s, o, o->s);
    if ((o->flags & 16) && target->visits > 0) visible = 0;
    if (!visible) return;
    if (s->cn == MAXC) die(s, "Забагато варіантів вибору");
    size_t a = strlen(start), b = strlen(only); char *t = grab(&s->run, a + b + 1); memcpy(t, start, a); memcpy(t + a, only, b);
    while (*t == ' ' || *t == '\t') t++;
    for (size_t n = strlen(t); n && (t[n - 1] == ' ' || t[n - 1] == '\t');) t[--n] = 0;
    s->ch[s->cn++] = (Choice){ t, target, fork_thread(s, cur(s)), !!(o->flags & 8) };
}

static int logic(Story *s, Obj *o)           /* 1, якщо об'єкт виконано і в текст він не йде */
{
    if (o->type == O_DIVERT) {
        if (o->cond && !truthy(s, pop(s))) return 1;
        if (o->by_var) { Obj *v = get_var(s, o->s); if (v->type != O_TARGET) die(s, "Помилка в історії: «%.40s» не вказує на розділ", o->s); s->diverted = find(s, v, v->s); }
        else { s->diverted = find(s, o, o->s); if (s->diverted.i < 0) s->diverted.i = 0; }   /* початок розділу, а не сам розділ */
        if (o->push) push_frame(s, o->push, s->on);
        return 1;
    }
    switch (o->type) {
    case O_CMD: command(s, o); return 1;
    case O_ASSIGN: assign(s, o, pop(s)); return 1;
    case O_VAR: push(s, get_var(s, o->s)); return 1;
    case O_COUNT: push(s, num(s, box_at(s, o, o->s)->visits)); return 1;
    case O_NATIVE: push(s, native(s, o->n)); return 1;
    default: return 0;
    }
}

static int advance(Story *s)
{
    Ptr p = top(s)->at; int ok = 1;
    if (!p.box) return 0;
    p.i++;
    while (p.i >= p.box->count) {
        ok = 0;
        if (!p.box->parent || p.box->index < 0) break;
        p.i = p.box->index + 1; p.box = p.box->parent; ok = 1;
    }
    if (!ok) p.box = NULL;
    top(s)->at = p;
    return ok;
}
static void next(Story *s)
{
    cur(s)->prev = top(s)->at;
    if (s->diverted.box) {
        top(s)->at = s->diverted; s->diverted.box = NULL;
        visit_changed(s);
        if (top(s)->at.box) return;
    }
    while (!advance(s)) {
        if (cur(s)->n > 1 && top(s)->type == 2) { pop_frame(s); if (top(s)->in_expr) push(s, obj(&s->run, O_VOID)); }
        else if (s->tn > 1) pop_thread(s);
        else return;
        if (!top(s)->at.box) return;
        cur(s)->prev = top(s)->at;
    }
}

static void step(Story *s)
{
    if (++s->steps > 2000000) die(s, "Історія зациклилася");
    Ptr p = top(s)->at; Obj *o = at(p);
    while (o && o->type == O_BOX) {
        visit(s, o, 1);
        if (!o->count) break;
        p.box = o; p.i = 0; o = at(p);
    }
    top(s)->at = p;
    int add = 1, thread = o && o->type == O_CMD && o->n == C_THREAD;
    if (o && logic(s, o)) add = 0;
    if (!top(s)->at.box) return;
    if (o && o->type == O_CHOICE) { make_choice(s, o); add = 0; }
    if (!o || o->type == O_BOX || o->type == O_TAG) add = 0;
    if (add) {
        if (o->type == O_VARPTR && o->n == -1) {
            Obj *v = obj(&s->run, O_VARPTR); v->s = o->s; v->n = temp_find(top(s)->temps, o->s) ? cur(s)->n : 0; o = v;
        }
        if (top(s)->in_expr) push(s, o); else out(s, o);
    }
    next(s);
    if (thread) { if (s->tn == 64) die(s, "Забагато паралельних гілок"); s->th[s->tn] = fork_thread(s, cur(s)); s->tn++; }
}

static void run(Story *s)
{
    s->steps = 0;
    while (top(s)->at.box) {
        step(s);
        if (!top(s)->at.box && s->cn && s->tn == 1) {     /* невидимий вибір спрацьовує, коли інших немає */
            int hidden = -1, seen = 0;
            for (int i = s->cn; i--;) if (s->ch[i].hidden) hidden = i; else seen = 1;
            if (hidden >= 0 && !seen) { Choice c = s->ch[hidden]; one_thread(s, c.thread); go(s, (Ptr){ c.target, -1 }, 0); }
        }
    }
}

/* ---- зовнішні функції ---- */

static void clean(char *t)                   /* як CleanOutputWhitespace: без зайвих пробілів */
{
    char *w = t, *line = t; int gap = 0;
    for (char *r = t; *r; r++) {
        if (*r == ' ' || *r == '\t') { gap = 1; continue; }
        if (*r != '\n' && gap && w != line) *w++ = ' ';
        gap = 0; *w++ = *r; if (*r == '\n') line = w;
    }
    *w = 0;
}

static void zero(Obj *b) { b->visits = b->turn = 0; for (int i = 0; i < b->count; i++) if (b->item[i]->type == O_BOX) zero(b->item[i]);
    for (int i = 0; i < b->named_count; i++) zero(b->named[i].box); }

static void collect_tags(Story *s)           /* «# назва: значення» на самому початку файлу */
{
    for (Obj *b = s->root; b && b->count;) {
        Obj *n = NULL; int on = 0;
        for (int i = 0; i < b->count; i++) {
            Obj *o = b->item[i];
            if (o->type == O_BOX && !on) { n = o; break; }
            if (o->type == O_TAG && s->tag_count < 32) s->tags[s->tag_count++] = o->s;
            else if (o->type == O_CMD && o->n == C_TAGON) on = 1; else if (o->type == O_CMD && o->n == C_TAGOFF) on = 0;
            else if (o->type == O_TEXT && on && s->tag_count < 32) s->tags[s->tag_count++] = o->s;
            else if (!(o->type == O_TEXT && (is_nl(o) || is_blank(o)))) return;
        }
        b = n;
    }
}

Story *ink_open(const char *json, char *err, int errlen)
{
    Story *s = calloc(1, sizeof *s); if (!s) abort();
    s->hash = 2166136261u;
    if (setjmp(s->fail)) { snprintf(err, errlen, "%s", s->err); ink_close(s); return NULL; }
    if (!memcmp(json, "\xef\xbb\xbf", strnlen(json, 3) == 3 ? 3 : 1)) json += 3;
    s->p = json; need(s, '{'); ws(s);
    int version = 0;
    while (*s->p != '}') {
        char *k = str(s); need(s, ':'); ws(s);
        if (!strcmp(k, "inkVersion")) version = number(s)->n;
        else if (!strcmp(k, "root")) s->root = value(s);
        else skip(s);
        ws(s); if (*s->p == ',') { s->p++; ws(s); }
    }
    if (!version || !s->root || s->root->type != O_BOX) die(s, "Це не історія ink");
    if (version < 19 || version > 21) die(s, "Непідтримувана версія ink: %d", version);
    collect_tags(s);
    s->th = grab(&s->file, 65 * sizeof *s->th);
    ink_restart(s, 1);
    if (*s->err) die(s, "%s", s->err);
    int n = 0;                               /* оголошення змінних теж закінчується на end, це не кінцівка */
    for (int i = 0; i < s->end_count; i++) {
        Obj *b = s->ends[i]; while (b->parent && b->parent != s->root) b = b->parent;
        if (!b->name || strcmp(b->name, "global decl")) s->ends[n++] = s->ends[i];
    }
    s->end_count = n;
    return s;
}
void ink_close(Story *s) { if (!s) return; drop(&s->file); drop(&s->run); free(s->ev); free(s->out); free(s->text); free(s); }

void ink_restart(Story *s, int seed)
{
    jmp_buf keep; memcpy(&keep, &s->fail, sizeof keep);
    drop(&s->run);
    s->en = s->on = s->cn = 0; s->globals = NULL; s->turn = -1; s->seed = seed; s->prev_random = 0;
    s->diverted.box = NULL; s->ending = -1; s->err[0] = 0;
    zero(s->root);
    if (!setjmp(s->fail)) {
        reset_stack(s);
        Obj *g = child(s->root, "global decl", 11);
        if (g) { go(s, (Ptr){ g, -1 }, 0); run(s); }
        reset_stack(s); top(s)->at = (Ptr){ s->root, 0 };
        s->en = s->on = 0; s->ending = -1; s->turn = -1;
        cur(s)->prev = (Ptr){ 0, -1 };
    }
    memcpy(&s->fail, &keep, sizeof keep);
}

const char *ink_continue(Story *s)
{
    if (*s->err) return "";
    s->on = 0;
    if (setjmp(s->fail)) s->cn = 0;
    else run(s);
    free(s->text); s->text = strdup(join(s, 0)->s); if (!s->text) abort();
    clean(s->text);
    return s->text;
}
static const Choice *choice(const Story *s, int i)
{
    for (int k = 0; k < s->cn; k++) if (!s->ch[k].hidden && !i--) return &s->ch[k];
    return NULL;
}
int ink_choice_count(const Story *s) { int n = 0; for (int k = 0; k < s->cn; k++) n += !s->ch[k].hidden; return n; }
const char *ink_choice(const Story *s, int i) { const Choice *c = choice(s, i); return c ? c->text : ""; }
unsigned ink_choice_id(const Story *s, int i)
{
    const Choice *c = choice(s, i); unsigned h = 2166136261u;
    if (c) for (Obj *b = c->target; b->parent; b = b->parent) {
        char t[16]; const char *k = b->name; if (!k) { snprintf(t, sizeof t, "%d", b->index); k = t; }
        do h = (h ^ (unsigned char)*k) * 16777619u; while (*k++);
    }
    return h;
}
int ink_choose(Story *s, int i)
{
    const Choice *c = choice(s, i); if (!c || i < 0) return 0;
    Choice k = *c;
    if (setjmp(s->fail)) return 0;
    one_thread(s, k.thread); go(s, (Ptr){ k.target, -1 }, 1);
    return 1;
}
int ink_ending(const Story *s) { return s->ending; }
int ink_ending_count(const Story *s) { return s->end_count; }
unsigned ink_hash(const Story *s) { return s->hash; }
const char *ink_error(const Story *s) { return s->err; }
const char *ink_tag(const Story *s, const char *key)
{
    size_t n = strlen(key);
    for (int i = 0; i < s->tag_count; i++) {
        const char *t = s->tags[i]; t += strspn(t, " ");
        if (!strncmp(t, key, n) && t[n] == ':') return t + n + 1 + strspn(t + n + 1, " ");
    }
    return NULL;
}
