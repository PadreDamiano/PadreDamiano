#include "problems.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_FILE (8 * 1024 * 1024)

/* ---- збірки ---- */

/* Межі окремих партій: дужки поза [значеннями]. */
static int split(Collection *c)
{
    int depth = 0, start = 0, cap = 0;
    c->count = 0; c->offset = c->length = NULL;
    for (int i = 0; c->data[i]; i++) {
        char ch = c->data[i];
        if (ch == '[' && depth) {
            for (i++; c->data[i] && c->data[i] != ']'; i++)
                if (c->data[i] == '\\' && c->data[i + 1]) i++;
            if (!c->data[i]) break;
        } else if (ch == '(') { if (!depth++) start = i; }
        else if (ch == ')' && depth && !--depth) {
            if (c->count == cap) {
                cap = cap ? cap * 2 : 64;
                int *o = realloc(c->offset, cap * sizeof *o);
                if (o) c->offset = o;
                int *l = realloc(c->length, cap * sizeof *l);
                if (l) c->length = l;
                if (!o || !l) return -1;
            }
            c->offset[c->count] = start;
            c->length[c->count++] = i + 1 - start;
        }
    }
    return c->count ? 0 : -1;
}

int collection_text(Collection *c, const char *text)
{
    c->data = (char *)text; c->owned = 0;
    return split(c);
}

static int append(Collection *c, size_t *len, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    if (n <= 0 || *len + n > MAX_FILE) { fclose(f); return -1; }
    char *d = realloc(c->data, *len + n + 2);
    if (!d) { fclose(f); return -1; }
    c->data = d;
    n = fread(d + *len, 1, n, f);
    fclose(f);
    for (long i = 0; i < n; i++) if (!d[*len + i]) d[*len + i] = ' ';
    *len += n;
    d[(*len)++] = '\n';
    d[*len] = 0;
    return 0;
}

static int by_name(const struct dirent **a, const struct dirent **b) { return strcasecmp((*a)->d_name, (*b)->d_name); }
static int is_sgf(const struct dirent *d)
{
    size_t n = strlen(d->d_name);
    return n > 4 && d->d_name[0] != '.' && !strcasecmp(d->d_name + n - 4, ".sgf");
}

int collection_open(Collection *c, const char *path)
{
    struct stat st;
    size_t len = 0;
    memset(c, 0, sizeof *c);
    c->owned = 1;
    if (stat(path, &st)) return -1;
    if (S_ISDIR(st.st_mode)) {
        struct dirent **e;
        int n = scandir(path, &e, is_sgf, by_name);
        for (int i = 0; i < n; i++) {
            char p[600];
            snprintf(p, sizeof p, "%s/%s", path, e[i]->d_name);
            append(c, &len, p);
            free(e[i]);
        }
        if (n >= 0) free(e);
    } else append(c, &len, path);
    if (!c->data || split(c)) { collection_close(c); return -1; }
    return 0;
}

/* Назва зі службового поля XT або ім'я файлу. */
int collection_title(const char *path, char *out, size_t n)
{
    char head[400] = "";
    FILE *f = fopen(path, "rb");
    if (f) { size_t k = fread(head, 1, sizeof head - 1, f); head[k] = 0; fclose(f); }
    char *t = strstr(head, "XT["), *e = t ? strchr(t, ']') : NULL;
    if (e) { snprintf(out, n, "%.*s", (int)(e - t - 3), t + 3); return 1; }
    const char *s = strrchr(path, '/');
    snprintf(out, n, "%s", s ? s + 1 : path);
    size_t k = strlen(out);
    if (k > 4 && !strcasecmp(out + k - 4, ".sgf")) out[k - 4] = 0;
    return 0;
}

void collection_close(Collection *c)
{
    if (c->owned) free(c->data);
    free(c->offset); free(c->length);
    memset(c, 0, sizeof *c);
}

/* ---- дерево задачі ---- */

typedef struct { const char *s, *end; Problem *p; int turn, marks, depth; } Parser;

static int turned(int size, int x, int y, int turn)
{
    if (turn & 1) x = size - 1 - x;
    if (turn & 2) y = size - 1 - y;
    if (turn & 4) { int t = x; x = y; y = t; }
    return y * size + x;
}

static int add_node(Problem *p, int parent)
{
    if (p->count == p->cap) {
        int cap = p->cap ? p->cap * 2 : 64;
        Node *n = realloc(p->nodes, cap * sizeof *n);
        if (!n) return -1;
        p->nodes = n; p->cap = cap;
    }
    int i = p->count++;
    memset(&p->nodes[i], 0, sizeof(Node));
    p->nodes[i].move = GO_NONE;
    if (parent >= 0) {
        int *l = &p->nodes[parent].child;
        while (*l) l = &p->nodes[*l].next;
        *l = i;
    }
    return i;
}

/* «Correct», «Also correct», але не «incorrect» і не «not correct». */
static int says_right(const char *t)
{
    for (const char *c = t; (c = strcasestr(c, "correct")); c += 7) {
        if (c - t >= 2 && !strncasecmp(c - 2, "in", 2)) continue;
        if (c - t >= 4 && !strncasecmp(c - 4, "not ", 4)) continue;
        if (c - t >= 7 && !strncasecmp(c - 7, "almost ", 7)) continue;
        return 1;
    }
    return strstr(t, "RIGHT") != NULL;
}

static int coord(Parser *q, const char *v, int n)
{
    int size = q->p->start.size;
    if (n == 0 || (n == 2 && !strncmp(v, "tt", 2) && size <= 19)) return GO_PASS;
    if (n < 2) return GO_NONE;
    int x = v[0] - 'a', y = v[1] - 'a';
    return x < 0 || y < 0 || x >= size || y >= size ? GO_NONE : turned(size, x, y, q->turn);
}

static int property(Parser *q, int node, const char *key, const char *v, int n)
{
    Problem *p = q->p;
    Node *d = &p->nodes[node];
    if (!strcmp(key, "SZ") && !node) {
        int s = atoi(v);
        if (s < 5 || s > GO_MAX) return -1;
        p->start.size = s;
    } else if (!strcmp(key, "AB") || !strcmp(key, "AW") || !strcmp(key, "AE")) {
        if (node) return 0;
        int a = coord(q, v, n < 2 ? n : 2), b = n == 5 && v[2] == ':' ? coord(q, v + 3, 2) : a, s = p->start.size;
        if (a < 0 || b < 0) return -1;
        int r0 = a / s < b / s ? a / s : b / s, r1 = a / s + b / s - r0;
        int c0 = a % s < b % s ? a % s : b % s, c1 = a % s + b % s - c0;
        for (int r = r0; r <= r1; r++) for (int c = c0; c <= c1; c++)
            p->start.at[r * s + c] = key[1] == 'B' ? BLACK_STONE : key[1] == 'W' ? WHITE_STONE : EMPTY;
    } else if (!strcmp(key, "PL") && !node) {
        p->start.turn = v[0] == 'W' || v[0] == 'w' || v[0] == '2' ? WHITE_STONE : BLACK_STONE;
    } else if (!strcmp(key, "B") || !strcmp(key, "W")) {
        d->color = key[0] == 'B' ? BLACK_STONE : WHITE_STONE;
        d->move = coord(q, v, n);
        if (d->move == GO_NONE) return -1;
    } else if (!strcmp(key, "C")) {
        free(d->text);
        if (!(d->text = malloc(n + 1))) return -1;
        int k = 0;
        for (int i = 0; i < n; i++) { if (v[i] == '\\' && i + 1 < n) i++; if (v[i] != '\r') d->text[k++] = v[i]; }
        d->text[k] = 0;
        if (node && says_right(d->text)) { d->right = 1; q->marks++; }
    } else if (!strcmp(key, "TE") && node) { d->right = 1; q->marks++; }
    return 0;
}

static int tree(Parser *q, int parent)
{
    char key[8] = ""; int kn = 0, node = parent;
    if (++q->depth > 400) return -1;
    while (q->s < q->end) {
        char ch = *q->s++;
        if (ch == ';') {
            if (q->p->count == 1 && !q->p->nodes[0].right && parent < 0) node = 0;
            else node = add_node(q->p, node < 0 ? 0 : node);
            if (node < 0) return -1;
            if (parent < 0) parent = 0;
            kn = 0;
        } else if (ch == '(') { if (tree(q, node)) return -1; }
        else if (ch == ')') { q->depth--; return 0; }
        else if (ch == '[') {
            const char *v = q->s;
            while (q->s < q->end && *q->s != ']') q->s += *q->s == '\\' ? 2 : 1;
            if (q->s >= q->end || node < 0) return -1;
            if (property(q, node, key, v, q->s - v)) return -1;
            q->s++; kn = 0;
        } else if (isupper((unsigned char)ch) && kn < 7) { key[kn++] = ch; key[kn] = 0; }
    }
    return -1;
}

static int spread(Problem *p, int i)
{
    int good = p->nodes[i].right;
    for (int c = p->nodes[i].child; c; c = p->nodes[c].next) good |= spread(p, c);
    return p->nodes[i].good = good;
}

/* Показуємо лише зайняту частину дошки; край, що поруч, теж видно. */
static void frame(Problem *p)
{
    int s = p->start.size, l = s, t = s, r = -1, b = -1;
#define SEE(q) do { int y = (q) / s, x = (q) % s; if (x < l) l = x; if (x > r) r = x; if (y < t) t = y; if (y > b) b = y; } while (0)
    for (int i = 0; i < s * s; i++) if (p->start.at[i]) SEE(i);
    for (int i = 0; i < p->count; i++) if (p->nodes[i].move >= 0) SEE(p->nodes[i].move);
#undef SEE
    if (r < 0) { l = t = 0; r = b = s - 1; }
    l -= 1; t -= 1; r += 1; b += 1;
    if (l <= 2) l = 0;
    if (t <= 2) t = 0;
    if (r >= s - 3) r = s - 1;
    if (b >= s - 3) b = s - 1;
    while (r - l < 7 && r - l < s - 1) { if (r < s - 1 && (l == 0 || l + r < s)) r++; else l--; }
    while (b - t < 7 && b - t < s - 1) { if (b < s - 1 && (t == 0 || t + b < s)) b++; else t--; }
    p->left = l; p->top = t; p->right = r; p->bottom = b;
}

int problem_load(Problem *p, const Collection *c, int index, int turn)
{
    memset(p, 0, sizeof *p);
    if (index < 0 || index >= c->count) return -1;
    board_init(&p->start, 19);
    p->start.turn = 0;
    const char *s = c->data + c->offset[index];
    Parser q = { s + 1, s + c->length[index], p, turn, 0, 0 };
    /* розмір потрібен раніше за координати, де б не стояло SZ */
    for (const char *z = s; z + 3 < q.end; z++)
        if (!strncmp(z, "SZ[", 3)) { int v = atoi(z + 3); if (v >= 5 && v <= GO_MAX) p->start.size = v; break; }
    if (add_node(p, -1) < 0 || tree(&q, -1) || !p->nodes[0].child) { problem_free(p); return -1; }
    if (!q.marks) {                              /* без позначок правильна перша лінія */
        int i = 0;
        while (p->nodes[i].child) i = p->nodes[i].child;
        p->nodes[i].right = 1;
    }
    spread(p, 0);
    if (!p->start.turn) p->start.turn = p->nodes[p->nodes[0].child].color;
    if (!p->start.turn) p->start.turn = BLACK_STONE;
    frame(p);
    return 0;
}

void problem_free(Problem *p)
{
    for (int i = 0; i < p->count; i++) free(p->nodes[i].text);
    free(p->nodes);
    memset(p, 0, sizeof *p);
}

int problem_child(const Problem *p, int node, int move)
{
    int found = 0;
    for (int c = p->nodes[node].child; c; c = p->nodes[c].next)
        if (p->nodes[c].move == move && (!found || p->nodes[c].good > p->nodes[found].good)) found = c;
    return found;
}

int problem_reply(const Problem *p, int node)
{
    int first = p->nodes[node].child;
    if (p->nodes[node].good)
        for (int c = first; c; c = p->nodes[c].next) if (p->nodes[c].good) return c;
    return first;
}
