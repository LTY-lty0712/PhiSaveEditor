/* ui_owner.c - 自绘按钮（BS_OWNERDRAW + 悬停跟踪） */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>

#include "theme.h"
#include "ui.h"

/* kind 属性：0 次要 1 主要 2 危险 */
static LRESULT CALLBACK BtnSub(HWND h, UINT msg, WPARAM wp, LPARAM lp,
                               UINT_PTR id, DWORD_PTR ref)
{
    (void)id; (void)ref;
    switch (msg) {
    case WM_MOUSEMOVE:
        if (!GetPropW(h, L"phot")) {
            SetPropW(h, L"phot", (HANDLE)1);
            InvalidateRect(h, NULL, TRUE);
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = h;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
        }
        break;
    case WM_MOUSELEAVE:
        if (GetPropW(h, L"phot")) {
            RemovePropW(h, L"phot");
            InvalidateRect(h, NULL, TRUE);
        }
        break;
    case WM_NCDESTROY:
        RemovePropW(h, L"phot");
        RemovePropW(h, L"pkind");
        break;
    }
    return DefSubclassProc(h, msg, wp, lp);
}

HWND ui_button(HWND parent, const wchar_t *text, int x, int y, int w, int h,
               int id, int kind)
{
    HWND hb = CreateWindowExW(0, L"BUTTON", text,
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                              x, y, w, h, parent, (HMENU)(INT_PTR)id,
                              GetModuleHandleW(NULL), NULL);
    if (!hb) return NULL;
    SetPropW(hb, L"pkind", (HANDLE)(INT_PTR)kind);
    SetWindowSubclass(hb, BtnSub, 1, 0);
    SendMessageW(hb, WM_SETFONT, (WPARAM)th_f_body, TRUE);
    if (g_app.nctrls < 160) g_app.ctrls[g_app.nctrls++] = hb;
    return hb;
}

void ui_draw_button(DRAWITEMSTRUCT *dis)
{
    int kind = (int)(INT_PTR)GetPropW(dis->hwndItem, L"pkind");
    int state = 0;
    if (GetPropW(dis->hwndItem, L"phot")) state = 1;
    if (dis->itemState & ODS_SELECTED) state = 2;
    if (dis->itemState & ODS_DISABLED) state = 3;

    wchar_t text[256] = L"";
    GetWindowTextW(dis->hwndItem, text, 256);

    RECT rc = dis->rcItem;
    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dis->hDC, &rc, bg);
    DeleteObject(bg);

    th_button(dis->hDC, rc, text, th_f_body, kind, state);
}
