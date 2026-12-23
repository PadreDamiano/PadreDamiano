/* Задачі: збірки у форматі SGF (вбудовані та з папки на рідері) і перевірка ходів. */
#ifndef PROBLEMS_H
#define PROBLEMS_H
#include "go.h"
#include <stddef.h>

#define BANK_LEVELS 3
extern const char *const bank[BANK_LEVELS];
extern const char *const bank_names[BANK_LEVELS];

/* Лише в особистій збірці: задачі Go Game Guru всередині програми. */
#ifdef WITH_GGG
#define GGG_LEVELS 3
extern const char *const ggg[GGG_LEVELS], *const ggg_files[GGG_LEVELS], *const ggg_names[GGG_LEVELS];
#endif

typedef struct {
    short move;                 /* точка, GO_PASS або GO_NONE у корені */
    unsigned char color, right; /* right: тут розв'язано */
    unsigned char good;         /* звідси ще можна прийти до розв'язку */
    int child, next;            /* індекси вузлів, 0 = немає */
    char *text;
} Node;

typedef struct {
    Board start;
    Node *nodes;                /* nodes[0] = корінь */
    int count, cap;
    int left, top, right, bottom;   /* частина дошки, яку варто показати */
} Problem;

typedef struct {
    char *data;                 /* весь текст збірки */
    int count, *offset, *length;
    int owned;
} Collection;

int  collection_text(Collection *c, const char *text);   /* вбудована */
int  collection_open(Collection *c, const char *path);    /* файл .sgf або папка з ними */
int  collection_title(const char *path, char *out, size_t n);
void collection_close(Collection *c);

/* turn: 0..7, поворот і віддзеркалення дошки. 0 = успіх. */
int  problem_load(Problem *p, const Collection *c, int index, int turn);
void problem_free(Problem *p);
int  problem_child(const Problem *p, int node, int move);  /* 0 = такого ходу немає */
int  problem_reply(const Problem *p, int node);            /* найкраща відповідь суперника */
#endif
