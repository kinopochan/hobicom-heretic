/* txt_main.h -- hobicom: Chocolate Doom の textscreen (SDL) の代わり
 *
 * Heretic の起動画面 (DOS の 80x25 の文字画面、src/heretic/d_main.c の initStartup など) だけが使う。
 * TXT_Init が 0 を返すので using_graphical_startup は立たず、ほかの関数は呼ばれない (呼ばれても何もしない)。
 * 起動のログは printf でテキスト面に出る */
#ifndef HOBICOM_TXT_MAIN_H
#define HOBICOM_TXT_MAIN_H

enum {
    TXT_COLOR_BLACK, TXT_COLOR_BLUE, TXT_COLOR_GREEN, TXT_COLOR_CYAN,
    TXT_COLOR_RED, TXT_COLOR_MAGENTA, TXT_COLOR_BROWN, TXT_COLOR_GREY,
    TXT_COLOR_DARK_GREY, TXT_COLOR_BRIGHT_BLUE, TXT_COLOR_BRIGHT_GREEN, TXT_COLOR_BRIGHT_CYAN,
    TXT_COLOR_BRIGHT_RED, TXT_COLOR_BRIGHT_MAGENTA, TXT_COLOR_YELLOW, TXT_COLOR_BRIGHT_WHITE
};

static inline int TXT_Init(void) { return 0; }
static inline void TXT_Shutdown(void) { }
static inline unsigned char *TXT_GetScreenData(void) { return 0; }
static inline void TXT_UpdateScreen(void) { }
static inline int TXT_GetChar(void) { return -1; }

#endif
