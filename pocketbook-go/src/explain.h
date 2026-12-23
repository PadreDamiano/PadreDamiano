/* Пояснення до задач: розв'язок і хибні ходи, сторінка за сторінкою. */
#ifndef EXPLAIN_H
#define EXPLAIN_H
#include "problems.h"

#define EX_MOVES 60
#define EX_PAGES 40

typedef struct {
    Board base;                     /* позиція до першого пронумерованого ходу */
    int first;                      /* номер першого ходу на діаграмі */
    int count;
    short move[EX_MOVES];
    unsigned char color[EX_MOVES];
    char title[120], text[2400];
} Page;

/* Що змінює хід: лише те, що видно на дошці. Порожній рядок, якщо сказати нічого. */
void explain_move(const Board *before, int move, int color, char *out, size_t n);
/* Підсумок гілки, що закінчується у вузлі: слова автора або мета задачі. */
void explain_end(const Problem *p, int node, char *out, size_t n);
/* failed: вузол, де гравець помилився (0 = немає); stray: хід, якого в дереві немає (GO_NONE = немає).
   Повертає кількість сторінок; пам'ять звільняє free(). */
int explain_build(const Problem *p, int failed, int stray, Page **pages);
/* Приблизна кількість рядків тексту при такій ширині в літерах. */
int explain_rows(const char *text, int width);
int has_cyrillic(const char *s);
#endif
