#ifndef WEAK_H
#define WEAK_H
#include "go.h"
/* GNU Go на всіх своїх рівнях грає майже однаково сильно, тому шкалу 1-10 створюємо самі:
   що нижчий рівень, то частіше замість найкращого ходу буде випадковий хід поруч із каменями. */
int engine_effort(int level);                       /* рівень самого GNU Go */
int weaken(const Board *b, int best, int level);    /* повертає хід, який справді зіграти */
#endif
