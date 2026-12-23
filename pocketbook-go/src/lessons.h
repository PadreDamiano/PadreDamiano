#ifndef LESSONS_H
#define LESSONS_H
typedef struct {
    const char *text;
    const char *rows[9];   /* X чорні, O білі, o позначена порожня точка */
    const char *answer;    /* правильні ходи через пробіл; NULL = просто читати */
    const char *done;      /* пояснення після правильного ходу */
    int captures;          /* скільки каменів має зняти хід (перевіряє тест) */
} Step;
typedef struct { const char *title; const Step *steps; int count; } Lesson;
extern const Lesson lessons[];
extern const int lesson_count;
#endif
