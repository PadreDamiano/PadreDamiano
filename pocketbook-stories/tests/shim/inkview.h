/* Мінімальна заміна InkView для перевірки на комп'ютері. Підписи як у справжньому inkview.h. */
#ifndef SHIM_INKVIEW_H
#define SHIM_INKVIEW_H
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>
#define FLASHDIR "/mnt/ext1"
#define EVT_INIT 21
#define EVT_EXIT 22
#define EVT_SHOW 23
#define EVT_KEYPRESS 25
#define EVT_POINTERUP 29
#define EVT_POINTERDOWN 30
#define EVT_POINTERCANCEL 45
#define IV_KEY_HOME 0x1a
#define IV_KEY_BACK 0x1b
#define IV_KEY_MENU 0x17
#define IV_KEY_PREV 0x18
#define IV_KEY_NEXT 0x19
#define ALIGN_LEFT 1
#define ALIGN_CENTER 2
#define ALIGN_RIGHT 4
#define VALIGN_TOP 16
#define VALIGN_MIDDLE 32
#define DEFAULTFONT "DejaVuSans"
#define DEFAULTFONTB "DejaVuSans-Bold"
#define DEFAULTFONTI "DejaVuSans-Oblique"
typedef struct ifont_s ifont;
typedef int (*iv_handler)(int, int, int);
typedef void (*iv_timerproc)();
void OpenScreen(); void InkViewMain(iv_handler h); void CloseApp();
int ScreenWidth(); int ScreenHeight(); void SetOrientation(int n); void SetPanelType(int t);
void ClearScreen(); void DrawPixel(int x, int y, int c); void FillArea(int x, int y, int w, int h, int c);
ifont *OpenFont(const char *name, int size, int aa); void SetFont(const ifont *f, int color);
char *DrawTextRect(int x, int y, int w, int h, const char *s, int flags);
int StringWidth(const char *s); void DrawString(int x, int y, const char *s);
void FullUpdate(); void PartialUpdate(int x, int y, int w, int h);
void SetWeakTimer(const char *name, iv_timerproc p, int ms); void ClearTimer(iv_timerproc p);
void iv_sleepmode(int on); int iv_mkdir(const char *p, mode_t m);
#endif
