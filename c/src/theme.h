/* theme.h - Fluent 风格绘制工具（纯 GDI） */
#ifndef THEME_H
#define THEME_H

#include <windows.h>

#define C_BG        RGB(247, 248, 250)
#define C_CARD      RGB(255, 255, 255)
#define C_LINE      RGB(235, 237, 240)
#define C_TEXT      RGB(24, 24, 28)
#define C_SUB       RGB(138, 143, 152)
#define C_TABON     RGB(236, 238, 244)
#define C_ACCENT    RGB(70, 120, 220)
#define C_FIELD     RGB(246, 247, 250)
#define C_OK        RGB(30, 150, 95)
#define C_WARN      RGB(200, 125, 35)
#define C_BAD       RGB(198, 62, 62)

enum {
    IC_INFO = 0, IC_CHART, IC_BOX, IC_CLOCK,
    IC_GEAR, IC_REFRESH, IC_SUN, IC_USER, IC_STAR, IC_KEY, IC_TROPHY,
    IC_DOWN, IC_UP, IC_CLOUD, IC_SAVE
};

extern HFONT th_f_body, th_f_small, th_f_title, th_f_big, th_f_num;

void th_init(void);
void th_done(void);

/* 圆角矩形 / 卡片 */
void th_round(HDC dc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF border);
void th_card(HDC dc, int x, int y, int w, int h);
void th_field_bg(HDC dc, int x, int y, int w, int h);

/* 文本 */
void th_text(HDC dc, int x, int y, int w, int h, const wchar_t *s,
             HFONT f, COLORREF c, UINT fmt);
void th_text_u8(HDC dc, int x, int y, int w, int h, const char *s,
                HFONT f, COLORREF c, UINT fmt);
int  th_str_w(HDC dc, const wchar_t *s, HFONT f);

/* 图标（线性描边） */
void th_icon(HDC dc, int x, int y, int size, int kind, COLORREF c);

/* 1px 水平线 */
void th_hline(HDC dc, int x, int y, int w, COLORREF c);

/* 自绘按钮：kind 0=次要 1=主要 2=危险；state 0=普通 1=悬停 2=按下 3=禁用 */
void th_button(HDC dc, RECT rc, const wchar_t *text, HFONT font,
               int kind, int state);

/* 小标签（如「已读」计数） */
void th_badge(HDC dc, int x, int y, const wchar_t *text, COLORREF bg, COLORREF fg);

#endif
