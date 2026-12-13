/* theme.c - Fluent 风格绘制实现 */
#include "theme.h"

#include <math.h>
#include <stdlib.h>

HFONT th_f_body, th_f_small, th_f_title, th_f_big, th_f_num;

void th_init(void)
{
    th_f_body = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
    th_f_small = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
    th_f_title = CreateFontW(-21, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
    th_f_big = CreateFontW(-27, 0, 0, 0, FW_BOLD, 0, 0, 0,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
    th_f_num = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH, L"Microsoft YaHei UI");
}

void th_done(void)
{
    if (th_f_body) DeleteObject(th_f_body);
    if (th_f_small) DeleteObject(th_f_small);
    if (th_f_title) DeleteObject(th_f_title);
    if (th_f_big) DeleteObject(th_f_big);
    if (th_f_num) DeleteObject(th_f_num);
}

void th_round(HDC dc, int x, int y, int w, int h, int r, COLORREF fill, COLORREF border)
{
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pn = (border == CLR_INVALID) ? CreatePen(PS_NULL, 0, RGB(0, 0, 0))
                                      : CreatePen(PS_SOLID, 1, border);
    HGDIOBJ ob = SelectObject(dc, br);
    HGDIOBJ op = SelectObject(dc, pn);
    if (border == CLR_INVALID) {
        /* 无边框时用填充画笔，避免 Pen 画出黑边 */
        HGDIOBJ ob2 = SelectObject(dc, GetStockObject(NULL_PEN));
        RoundRect(dc, x, y, x + w, y + h, r, r);
        SelectObject(dc, ob2);
    } else {
        RoundRect(dc, x, y, x + w, y + h, r, r);
    }
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(br);
    DeleteObject(pn);
}

void th_card(HDC dc, int x, int y, int w, int h)
{
    /* 极淡的外发光，模拟卡片阴影 */
    th_round(dc, x, y + 1, w, h, 12, RGB(249, 250, 252), CLR_INVALID);
    th_round(dc, x, y, w, h, 12, C_CARD, C_LINE);
}

void th_field_bg(HDC dc, int x, int y, int w, int h)
{
    th_round(dc, x, y, w, h, 6, C_FIELD, CLR_INVALID);
}

void th_hline(HDC dc, int x, int y, int w, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ o = SelectObject(dc, p);
    MoveToEx(dc, x, y, NULL);
    LineTo(dc, x + w, y);
    SelectObject(dc, o);
    DeleteObject(p);
}

void th_text(HDC dc, int x, int y, int w, int h, const wchar_t *s,
             HFONT f, COLORREF c, UINT fmt)
{
    RECT rc = { x, y, x + w, y + h };
    int om = SetBkMode(dc, TRANSPARENT);
    COLORREF oc = SetTextColor(dc, c);
    HGDIOBJ of = SelectObject(dc, f ? f : th_f_body);
    DrawTextW(dc, s, -1, &rc, fmt);
    SelectObject(dc, of);
    SetTextColor(dc, oc);
    SetBkMode(dc, om);
}

void th_text_u8(HDC dc, int x, int y, int w, int h, const char *s,
                HFONT f, COLORREF c, UINT fmt)
{
    wchar_t *wb = (wchar_t *)malloc(sizeof(wchar_t) * 4096);
    if (!wb) return;
    MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, wb, 4096);
    th_text(dc, x, y, w, h, wb, f, c, fmt);
    free(wb);
}

int th_str_w(HDC dc, const wchar_t *s, HFONT f)
{
    HGDIOBJ of = SelectObject(dc, f ? f : th_f_body);
    SIZE sz;
    GetTextExtentPoint32W(dc, s, (int)wcslen(s), &sz);
    SelectObject(dc, of);
    return sz.cx;
}

/* ------------------------------------------------------------------ */
/* 线性图标                                                           */
/* ------------------------------------------------------------------ */

void th_icon(HDC dc, int x, int y, int size, int kind, COLORREF c)
{
    HPEN p = CreatePen(PS_SOLID, 1, c);
    HGDIOBJ op = SelectObject(dc, p);
    HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));

    int cx = x + size / 2, cy = y + size / 2;
    int r = size / 2 - 1;
    if (r < 3) r = 3;

    switch (kind) {
    case IC_INFO:
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        MoveToEx(dc, cx, cy - r + 3, NULL);
        LineTo(dc, cx, cy - r + 3);
        MoveToEx(dc, cx, cy - 1, NULL);
        LineTo(dc, cx, cy + r - 3);
        break;
    case IC_CHART:
        MoveToEx(dc, x + 1, y + size - 3, NULL);
        LineTo(dc, x + size - 2, y + size - 3);
        MoveToEx(dc, x + 2, y + size - 4, NULL);
        LineTo(dc, x + size / 2, y + size / 2);
        LineTo(dc, x + size - 3, y + 2);
        break;
    case IC_BOX:
        Rectangle(dc, x + 2, y + 2, x + size - 2, y + size - 2);
        MoveToEx(dc, x + 2, y + size / 2 + 1, NULL);
        LineTo(dc, x + size - 2, y + size / 2 + 1);
        break;
    case IC_CLOCK:
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        MoveToEx(dc, cx, cy, NULL);
        LineTo(dc, cx, cy - r + 3);
        MoveToEx(dc, cx, cy, NULL);
        LineTo(dc, cx + r - 4, cy + 2);
        break;
    case IC_GEAR:
        for (int i = 0; i < 8; i++) {
            double a = i * 3.14159265358979 / 4.0;
            int x1 = cx + (int)(cos(a) * (r - 3));
            int y1 = cy + (int)(sin(a) * (r - 3));
            int x2 = cx + (int)(cos(a) * r);
            int y2 = cy + (int)(sin(a) * r);
            MoveToEx(dc, x1, y1, NULL);
            LineTo(dc, x2, y2);
        }
        Ellipse(dc, cx - r + 4, cy - r + 4, cx + r - 4, cy + r - 4);
        break;
    case IC_REFRESH:
        Arc(dc, cx - r, cy - r, cx + r, cy + r, cx + r, cy, cx, cy - r);
        Arc(dc, cx - r, cy - r, cx + r, cy + r, cx - r, cy, cx, cy + r);
        MoveToEx(dc, cx + r - 2, cy - r + 1, NULL);
        LineTo(dc, cx + r, cy - 2);
        LineTo(dc, cx + r - 4, cy - 1);
        break;
    case IC_SUN:
        Ellipse(dc, cx - 3, cy - 3, cx + 3, cy + 3);
        for (int i = 0; i < 8; i++) {
            double a = i * 3.14159265358979 / 4.0;
            MoveToEx(dc, cx + (int)(cos(a) * 5), cy + (int)(sin(a) * 5), NULL);
            LineTo(dc, cx + (int)(cos(a) * (r - 1)), cy + (int)(sin(a) * (r - 1)));
        }
        break;
    case IC_USER:
        Ellipse(dc, cx - 3, cy - r + 1, cx + 3, cy - r + 7);
        Arc(dc, cx - r + 2, cy + 1, cx + r - 2, cy + r + 3, cx + r, cy + 4, cx - r, cy + 4);
        break;
    case IC_STAR:
        for (int i = 0; i < 5; i++) {
            double a1 = -3.14159265 / 2 + i * 2 * 3.14159265 / 5;
            double a2 = a1 + 3.14159265 / 5;
            int x1 = cx + (int)(cos(a1) * r);
            int y1 = cy + (int)(sin(a1) * r);
            int x2 = cx + (int)(cos(a2) * (r / 2));
            int y2 = cy + (int)(sin(a2) * (r / 2));
            if (i == 0) MoveToEx(dc, x1, y1, NULL);
            else LineTo(dc, x1, y1);
            LineTo(dc, x2, y2);
        }
        break;
    case IC_KEY:
        Ellipse(dc, cx - r, cy - 3, cx - r + 8, cy + 5);
        MoveToEx(dc, cx - r + 7, cy + 1, NULL);
        LineTo(dc, cx + r - 1, cy + 1);
        MoveToEx(dc, cx + r - 4, cy + 1, NULL);
        LineTo(dc, cx + r - 4, cy + 5);
        break;
    case IC_TROPHY:
        Arc(dc, cx - 5, cy - r, cx + 5, cy + 3, cx - 5, cy + 2, cx + 5, cy + 2);
        MoveToEx(dc, cx, cy + 2, NULL);
        LineTo(dc, cx, cy + r - 2);
        MoveToEx(dc, cx - 4, cy + r - 2, NULL);
        LineTo(dc, cx + 4, cy + r - 2);
        break;
    case IC_SAVE:
        Rectangle(dc, x + 2, y + 2, x + size - 2, y + size - 2);
        Rectangle(dc, x + 5, y + 2, x + size - 5, y + 7);
        Rectangle(dc, x + 5, y + size - 8, x + size - 5, y + size - 2);
        break;
    case IC_CLOUD:
        Arc(dc, cx - r, cy - 2, cx - r + 11, cy + 9, cx - r + 5, cy - 2, cx - r, cy + 4);
        Arc(dc, cx - 5, cy - 7, cx + 5, cy + 3, cx - 4, cy - 4, cx + 4, cy - 4);
        Arc(dc, cx + 2, cy - 3, cx + r, cy + 9, cx + r - 2, cy + 4, cx + r - 6, cy + 2);
        MoveToEx(dc, cx - r + 3, cy + 8, NULL);
        LineTo(dc, cx + r - 4, cy + 8);
        break;
    case IC_DOWN:
        MoveToEx(dc, cx, cy - r + 2, NULL);
        LineTo(dc, cx, cy + r - 3);
        MoveToEx(dc, cx - 4, cy + r - 7, NULL);
        LineTo(dc, cx, cy + r - 3);
        LineTo(dc, cx + 4, cy + r - 7);
        break;
    case IC_UP:
        MoveToEx(dc, cx, cy + r - 2, NULL);
        LineTo(dc, cx, cy - r + 3);
        MoveToEx(dc, cx - 4, cy - r + 7, NULL);
        LineTo(dc, cx, cy - r + 3);
        LineTo(dc, cx + 4, cy - r + 7);
        break;
    default:
        Ellipse(dc, cx - r, cy - r, cx + r, cy + r);
        break;
    }

    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(p);
}

/* ------------------------------------------------------------------ */
/* 按钮                                                               */
/* ------------------------------------------------------------------ */

void th_button(HDC dc, RECT rc, const wchar_t *text, HFONT font,
               int kind, int state)
{
    COLORREF fill, border, fg;

    if (kind == 1) {                 /* 主要：蓝底白字 */
        fill = (state == 2) ? RGB(44, 86, 168) : (state == 1) ? RGB(62, 108, 205) : RGB(70, 120, 220);
        border = fill;
        fg = RGB(255, 255, 255);
    } else if (kind == 2) {          /* 危险：白底红字 */
        fill = (state == 2) ? RGB(250, 235, 235) : (state == 1) ? RGB(253, 243, 243) : RGB(255, 255, 255);
        border = RGB(226, 186, 186);
        fg = RGB(198, 62, 62);
    } else {                         /* 次要：白底深字 */
        fill = (state == 2) ? RGB(236, 238, 243) : (state == 1) ? RGB(245, 246, 249) : RGB(255, 255, 255);
        border = (state == 1) ? RGB(200, 206, 216) : RGB(214, 219, 228);
        fg = RGB(48, 50, 58);
    }

    if (state == 3) {
        fill = RGB(246, 247, 249);
        border = RGB(228, 231, 237);
        fg = RGB(170, 175, 185);
    }

    th_round(dc, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, 6, fill, border);

    /* 文字整体下移 1px，视觉上更居中 */
    RECT tr = rc;
    tr.top += 1;
    th_text(dc, tr.left, tr.top, tr.right - tr.left, tr.bottom - tr.top,
            text, font, fg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

void th_badge(HDC dc, int x, int y, const wchar_t *text, COLORREF bg, COLORREF fg)
{
    int w = th_str_w(dc, text, th_f_small) + 14;
    th_round(dc, x, y, w, 18, 9, bg, CLR_INVALID);
    th_text(dc, x, y, w, 18, text, th_f_small, fg,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}
