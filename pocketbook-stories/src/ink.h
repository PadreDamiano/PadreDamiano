/* Рушій історій у форматі ink (скомпільований JSON, inkVersion 19-21). Без списків (LIST) і зовнішніх функцій. */
#ifndef INK_H
#define INK_H
typedef struct Story Story;
Story *ink_open(const char *json, char *err, int errlen);   /* NULL і пояснення, якщо файл не підходить */
void ink_close(Story *s);
void ink_restart(Story *s, int seed);
const char *ink_continue(Story *s);          /* увесь текст до наступного вибору; абзаци через \n */
int ink_choice_count(const Story *s);
const char *ink_choice(const Story *s, int i);
unsigned ink_choice_id(const Story *s, int i);   /* однаковий для того самого варіанта в різних проходженнях */
int ink_choose(Story *s, int i);             /* 0, якщо такого варіанта немає */
int ink_ending(const Story *s);              /* номер кінцівки від 0 або -1, якщо кінцівки не було */
int ink_ending_count(const Story *s);        /* скільки всього «-> END» в історії */
unsigned ink_hash(const Story *s);           /* структура без тексту: виправлення описок не псує збережень */
const char *ink_tag(const Story *s, const char *key);   /* «# title: ...» на початку файлу або NULL */
const char *ink_error(const Story *s);       /* порожній рядок, якщо все гаразд */
#endif
