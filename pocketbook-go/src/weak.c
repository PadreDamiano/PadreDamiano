#include "weak.h"
#include <stdlib.h>

static const int blunders[11] = { 0, 60, 45, 34, 25, 18, 12, 7, 3, 0, 0 };   /* відсотки */

int engine_effort(int level) { return level >= 10 ? 10 : level == 9 ? 5 : 1; }

static int own_eye(const Board *b, int p, int me)
{
    int r = p / b->size, c = p % b->size;
    return (r == 0 || b->at[p - b->size] == me) && (r == b->size - 1 || b->at[p + b->size] == me) &&
           (c == 0 || b->at[p - 1] == me) && (c == b->size - 1 || b->at[p + 1] == me);
}

static int near_stone(const Board *b, int p)
{
    int s = b->size, r = p / s, c = p % s;
    for (int y = r - 2; y <= r + 2; y++) for (int x = c - 2; x <= c + 2; x++)
        if (y >= 0 && x >= 0 && y < s && x < s && b->at[y * s + x]) return 1;
    return 0;
}

int weaken(const Board *b, int best, int level)
{
    if (best < 0 || level < 1 || level > 10 || rand() % 100 >= blunders[level]) return best;
    int list[GO_POINTS], n = 0;
    for (int p = 0; p < b->size * b->size; p++) {
        if (b->at[p] || !near_stone(b, p) || own_eye(b, p, b->turn)) continue;
        Board t = *b;
        int libs;
        if (board_play(&t, p) < 0) continue;
        board_chain(&t, p, NULL, &libs);
        if (libs > 1) list[n++] = p;                 /* не ставимо камінь одразу під захоплення */
    }
    return n ? list[rand() % n] : best;
}
