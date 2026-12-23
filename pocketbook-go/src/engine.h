/* GNU Go в окремому процесі. Запит не блокує екран: відповідь забирає engine_poll(). */
#ifndef ENGINE_H
#define ENGINE_H
#include "go.h"
#include <stddef.h>

enum { ENGINE_IDLE, ENGINE_WAIT, ENGINE_DONE, ENGINE_FAIL };

#define ENGINE_REPLY 8192

/* Надсилає всю позицію заново і команди cmd, розділені ';'. Відповіді розділено '|'. 0 = надіслано. */
int  engine_ask(const Game *g, int level, const char *cmd);
int  engine_poll(char *reply, size_t n);
int  engine_busy(void);
void engine_stop(void);              /* також скасовує обдумування */
int  engine_child(void);             /* точка входу дочірнього процесу */
#endif
