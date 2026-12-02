/* txt_io.h -- hobicom: Chocolate Doom の textscreen (SDL) の代わり (txt_main.h を見る) */
#ifndef HOBICOM_TXT_IO_H
#define HOBICOM_TXT_IO_H

static inline void TXT_PutChar(int c) { (void)c; }
static inline void TXT_Puts(const char *s) { (void)s; }
static inline void TXT_GotoXY(int x, int y) { (void)x; (void)y; }
static inline void TXT_FGColor(int c) { (void)c; }
static inline void TXT_BGColor(int c, int blinking) { (void)c; (void)blinking; }

#endif
