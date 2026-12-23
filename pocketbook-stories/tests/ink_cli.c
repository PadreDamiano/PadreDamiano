/* Проходить історію за списками виборів зі stdin: рядок = «зерно вибір вибір ...». Друкує все, що побачив би читач. */
#include "../src/ink.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb"); if (argc < 2 || !f) return 2;
    static char j[8 << 20], l[1 << 16], err[200]; j[fread(j, 1, sizeof j - 1, f)] = 0;
    Story *s = ink_open(j, err, sizeof err);
    if (!s) { printf("НЕ ВІДКРИТО: %s\n", err); return 3; }
    while (fgets(l, sizeof l, stdin)) {
        char *t = strtok(l, " \n"); ink_restart(s, atoi(t)); printf("=== %s\n", t);
        for (;;) {
            printf("%s", ink_continue(s));
            for (int i = 0; i < ink_choice_count(s); i++) printf("* %s\n", ink_choice(s, i));
            if (*ink_error(s)) { printf("ПОМИЛКА %s\n", ink_error(s)); break; }
            if (!(t = strtok(NULL, " \n"))) break;
            printf("> %s\n", t);
            if (!ink_choose(s, atoi(t))) { printf("НЕМА ВАРІАНТА\n"); break; }
        }
        printf("--- кінцівка %d\n", ink_ending(s));
    }
    ink_close(s); return 0;
}
