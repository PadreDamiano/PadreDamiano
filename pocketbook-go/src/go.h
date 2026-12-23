/* Правила ґо: дошка, захоплення, ко, підрахунок, SGF. Без залежностей від PocketBook. */
#ifndef GO_H
#define GO_H
#include <stddef.h>

#define GO_MAX 19
#define GO_POINTS (GO_MAX * GO_MAX)
#define GO_MAX_MOVES 1200
#define GO_PASS (-1)
#define GO_NONE (-2)

enum { EMPTY = 0, BLACK_STONE = 1, WHITE_STONE = 2 };
#define OTHER(c) (3 - (c))

typedef struct {
    int size;
    unsigned char at[GO_POINTS];   /* індекс = рядок * size + стовпчик, рядок 0 зверху */
    int captures[3];               /* captures[c]: скільки каменів захопив колір c */
    int ko;                        /* заборонена через ко точка або GO_NONE */
    int turn;
} Board;

enum { MODE_ENGINE = 0, MODE_TWO = 1 };

typedef struct {
    int size, mode, human, level, handicap;
    int counted;                   /* результат уже додано до статистики */
    double komi;
    char name[3][48];              /* імена гравців із чужих SGF */
    int count;
    short moves[GO_MAX_MOVES];     /* точка або GO_PASS */
    char result[16];               /* "", "B+3.5", "W+R" ... */
    Board start;                   /* позиція до першого ходу */
    Board board;                   /* позиція після всіх ходів */
} Game;

typedef struct {
    unsigned char owner[GO_POINTS]; /* EMPTY = нейтральна */
    int territory[3], prisoners[3];
    double total[3];
} Score;

void board_init(Board *b, int size);
int  board_play(Board *b, int point);              /* >=0: захоплено каменів; -1: хід неможливий */
int  board_legal(const Board *b, int point);
int  board_atari(const Board *b, int color);       /* точка групи з одним диханням або GO_NONE */
int  board_chain(const Board *b, int point, int *out, int *liberties);

void   game_init(Game *g, int size, int mode, int human, int level, int handicap);
int    game_play(Game *g, int point);              /* як board_play; GO_PASS дозволено */
void   game_truncate(Game *g, int count);
int    game_over(const Game *g);                   /* два паси поспіль */
int    game_last(const Game *g);                   /* останній хід або GO_NONE */
int    max_handicap(int size);
int    handicap_points(int size, int n, int *out);

void score_count(const Board *b, const unsigned char *dead, double komi, Score *s);
void score_result(const Score *s, char *out, size_t n);

void point_name(int size, int point, char *out);   /* "E5", "pass" */
int  point_parse(int size, const char *s);         /* GO_NONE, якщо не розпізнано */

int sgf_save(const Game *g, const char *path, const char *date);
int sgf_load(Game *g, const char *path);
#endif
