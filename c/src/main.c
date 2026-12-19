/* main.c - PhiSave C 版：Fluent 风格窗口框架 */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "pssave.h"
#include "psmeta.h"
#include "psversion.h"
#include "theme.h"
#include "ui.h"

ps_app g_app;
ps_card g_cards[32];
int g_ncards;

static const char *TAB_LABELS[PS_VIEW_COUNT] = {
    "基础信息", "剧情进度", "章节解锁", "成绩记录", "货币解锁",
    "收藏 Key", "游戏设置", "玩家资料", "原始数据", "改动预览"
};

static HBRUSH s_bg;
static int s_hot = -1;

/* ------------------------------------------------------------------ */
/* 字符串                                                             */
/* ------------------------------------------------------------------ */

void u8_to_w(const char *s, wchar_t *out, int n)
{
    if (!s) s = "";
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n);
    out[n - 1] = 0;
}

void w_to_u8(const wchar_t *s, char *out, int n)
{
    if (!s) s = L"";
    WideCharToMultiByte(CP_UTF8, 0, s, -1, out, n, NULL, NULL);
    out[n - 1] = 0;
}

/* ------------------------------------------------------------------ */
/* 卡片注册                                                           */
/* ------------------------------------------------------------------ */

void ui_card(int x, int y, int w, int h)
{
    if (g_ncards < 32) {
        g_cards[g_ncards].x = x;
        g_cards[g_ncards].y = y;
        g_cards[g_ncards].w = w;
        g_cards[g_ncards].h = h;
        g_ncards++;
    }
}

/* ------------------------------------------------------------------ */
/* 控件                                                               */
/* ------------------------------------------------------------------ */

HWND ui_add(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style,
            int x, int y, int w, int h, int id, HFONT font)
{
    HWND real_parent = g_app.hpage ? g_app.hpage : parent;
    HWND hw = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                              x, y, w, h, real_parent, (HMENU)(INT_PTR)id,
                              GetModuleHandleW(NULL), NULL);
    if (hw && font) SendMessageW(hw, WM_SETFONT, (WPARAM)font, TRUE);
    if (hw && g_app.nctrls < 160) g_app.ctrls[g_app.nctrls++] = hw;
    if (g_app.hpage && y + h + 10 > g_app.page_h) g_app.page_h = y + h + 10;
    return hw;
}

void ui_clear_ctrls(ps_app *a)
{
    if (a->hpage && IsWindow(a->hpage)) DestroyWindow(a->hpage);
    a->hpage = NULL;
    for (int i = 0; i < a->nctrls; i++)
        if (IsWindow(a->ctrls[i])) DestroyWindow(a->ctrls[i]);
    a->nctrls = 0;
}

/* ------------------------------------------------------------------ */
/* 状态                                                               */
/* ------------------------------------------------------------------ */

void ui_status(const wchar_t *text, int kind)
{
    wcsncpy(g_app.status_text, text, 511);
    g_app.status_text[511] = 0;
    g_app.status_kind = kind;
    if (g_app.hstatus) InvalidateRect(g_app.hstatus, NULL, TRUE);
}

void ui_mark_dirty(void)
{
    g_app.dirty = 1;
    if (g_app.hstatus) InvalidateRect(g_app.hstatus, NULL, TRUE);
}

/* ------------------------------------------------------------------ */
/* 尺寸辅助                                                           */
/* ------------------------------------------------------------------ */

static int win_w(void)
{
    RECT rc;
    GetClientRect(g_app.hwnd, &rc);
    return rc.right > 400 ? rc.right : 1080;
}

static int tab_w(void)
{
    int w = win_w() / PS_VIEW_COUNT;
    return w < 80 ? 80 : w;
}

/* ------------------------------------------------------------------ */
/* 顶栏与标签栏                                                       */
/* ------------------------------------------------------------------ */

enum { BTN_OPEN = 0, BTN_CLOUD = 1, BTN_UP = 2, BTN_BACKUP = 3, BTN_SAVE = 4 };
#define TOP_BTN_COUNT 5

static RECT top_btn_rect(int i)
{
    int w = win_w();
    int bw = 36, gap = 6;
    int x = w - 16 - (TOP_BTN_COUNT - i) * (bw + gap) + gap;
    RECT r = { x, 10, x + bw, 10 + bw };
    return r;
}

static void paint_chrome(HDC dc)
{
    int w = win_w();
    RECT full = { 0, 0, w, PS_BODY_Y };

    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(dc, &full, bg);
    DeleteObject(bg);

    th_text(dc, 20, 8, 460, 40, L"PhiSave  存档工坊", th_f_title, C_TEXT,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    /* 版本号：右对齐贴在图标的左边，随 psversion.h 走 */
    {
        int vright = w - 16 - TOP_BTN_COUNT * (36 + 6) - 8;
        th_text(dc, vright - 90, 8, 90, 40, L"v" PS_VERSION_W, th_f_small,
                RGB(158, 163, 173), DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    for (int i = 0; i < TOP_BTN_COUNT; i++) {
        RECT r = top_btn_rect(i);
        if (s_hot == 100 + i) {
            th_round(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 8,
                     RGB(238, 240, 245), CLR_INVALID);
        }
        int ic;
        switch (i) {
        case BTN_OPEN:   ic = IC_BOX;   break;
        case BTN_CLOUD:  ic = IC_CLOUD; break;
        case BTN_UP:     ic = IC_UP;    break;
        case BTN_BACKUP: ic = IC_DOWN;  break;
        default:         ic = IC_SAVE;  break;
        }
        th_icon(dc, r.left + 10, r.top + 10, 16, ic,
                s_hot == 100 + i ? C_TEXT : RGB(110, 115, 125));
    }

    int tw = tab_w();
    for (int i = 0; i < PS_VIEW_COUNT; i++) {
        RECT tr = { i * tw, PS_TOP_H, (i + 1) * tw, PS_TOP_H + PS_TAB_H };
        int on = (i == g_app.view);

        if (on) {
            HBRUSH b = CreateSolidBrush(C_TABON);
            FillRect(dc, &tr, b);
            DeleteObject(b);
        } else if (s_hot == i) {
            HBRUSH b = CreateSolidBrush(RGB(244, 245, 248));
            FillRect(dc, &tr, b);
            DeleteObject(b);
        }

        wchar_t wt[64];
        u8_to_w(TAB_LABELS[i], wt, 64);
        th_text(dc, tr.left, tr.top + 6, tw, PS_TAB_H - 12, wt,
                th_f_body, on ? C_TEXT : C_SUB,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        if (on) {
            RECT ul = { tr.left + tw / 2 - 24, PS_TOP_H + PS_TAB_H - 3,
                        tr.left + tw / 2 + 24, PS_TOP_H + PS_TAB_H - 1 };
            HBRUSH b = CreateSolidBrush(RGB(70, 72, 82));
            FillRect(dc, &ul, b);
            DeleteObject(b);
        }
    }

    th_hline(dc, 0, PS_BODY_Y - 1, w, C_LINE);
}

/* ------------------------------------------------------------------ */
/* 内容页                                                             */
/* ------------------------------------------------------------------ */

static LRESULT CALLBACK PageProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        for (int i = 0; i < g_ncards; i++)
            th_card(dc, g_cards[i].x, g_cards[i].y, g_cards[i].w, g_cards[i].h);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(h, &rc);
        FillRect((HDC)wp, &rc, s_bg);
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
        SetBkColor((HDC)wp, RGB(255, 255, 255));
        return (LRESULT)GetStockObject(WHITE_BRUSH);

    case WM_DRAWITEM:
        ui_draw_button((DRAWITEMSTRUCT *)lp);
        return TRUE;

    /* 控件都挂在页面容器上，命令和通知必须转给主窗口，
       否则按钮点了没反应、ListView 选中/排序也收不到 */
    case WM_COMMAND:
        return SendMessageW(g_app.hwnd, WM_COMMAND, wp, lp);

    case WM_NOTIFY:
        return SendMessageW(g_app.hwnd, WM_NOTIFY, wp, lp);
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static LRESULT CALLBACK ContentProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND: {
        RECT rc;
        GetClientRect(h, &rc);
        FillRect((HDC)wp, &rc, s_bg);
        return 1;
    }
    case WM_COMMAND:
        return SendMessageW(g_app.hwnd, WM_COMMAND, wp, lp);

    case WM_MOUSEWHEEL: {
        int d = GET_WHEEL_DELTA_WPARAM(wp);
        for (int k = 0; k < 3; k++)
            SendMessageW(h, WM_VSCROLL, (WPARAM)(d > 0 ? SB_LINEUP : SB_LINEDOWN), 0);
        return 0;
    }
    case WM_VSCROLL: {
        RECT rc;
        GetClientRect(h, &rc);
        int view_h = rc.bottom;
        int maxscroll = g_app.page_h - view_h;
        if (maxscroll <= 0) { g_app.scroll_y = 0; return 0; }

        SCROLLINFO si;
        memset(&si, 0, sizeof(si));
        si.cbSize = sizeof(si);
        si.fMask = SIF_ALL;
        GetScrollInfo(h, SB_VERT, &si);

        int pos = si.nPos;
        switch (LOWORD(wp)) {
        case SB_LINEUP:   pos -= 40; break;
        case SB_LINEDOWN: pos += 40; break;
        case SB_PAGEUP:   pos -= view_h; break;
        case SB_PAGEDOWN: pos += view_h; break;
        case SB_THUMBTRACK:
        case SB_THUMBPOSITION: pos = si.nTrackPos; break;
        }
        if (pos < 0) pos = 0;
        if (pos > maxscroll) pos = maxscroll;
        g_app.scroll_y = pos;
        si.fMask = SIF_POS;
        si.nPos = pos;
        SetScrollInfo(h, SB_VERT, &si, TRUE);
        if (g_app.hpage)
            SetWindowPos(g_app.hpage, NULL, 0, -pos, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        return 0;
    }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static LRESULT CALLBACK StatusProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        HBRUSH b = CreateSolidBrush(C_BG);
        FillRect(dc, &rc, b);
        DeleteObject(b);

        COLORREF col = C_SUB;
        if (g_app.status_kind == 1) col = C_OK;
        else if (g_app.status_kind == 2) col = C_BAD;
        th_text(dc, 20, 0, rc.right - 340, rc.bottom, g_app.status_text,
                th_f_small, col, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

        if (g_app.save) {
            wchar_t right[256];
            if (g_app.dirty)
                swprintf(right, 256, L"有未写入的改动  ·  点 ↑ 上传云端或导出文件");
            else
                swprintf(right, 256, L"%d 首曲目  ·  %d 个 Key  ·  %s",
                         g_app.save->rec.nrecords, g_app.save->keys.nkeys,
                         g_app.save->nwarnings ? L"有告警" : L"无告警");
            th_text(dc, rc.right - 340, 0, 320, rc.bottom, right,
                    th_f_small, g_app.dirty ? C_WARN : C_SUB,
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* 布局                                                               */
/* ------------------------------------------------------------------ */

static void layout(ps_app *a)
{
    RECT rc;
    GetClientRect(a->hwnd, &rc);
    int w = rc.right, h = rc.bottom;

    MoveWindow(a->hcontent, 0, PS_BODY_Y, w, h - PS_BODY_Y - PS_STATUS_H, TRUE);
    MoveWindow(a->hstatus, 0, h - PS_STATUS_H, w, PS_STATUS_H, TRUE);

    HWND ov = GetDlgItem(a->hcontent, 9999);
    if (ov) MoveWindow(ov, 0, 0, w, h - PS_BODY_Y - PS_STATUS_H, TRUE);

    InvalidateRect(a->hwnd, NULL, TRUE);
}

/* ------------------------------------------------------------------ */
/* 缩放重排                                                           */
/* ------------------------------------------------------------------ */

#define TIMER_REFLOW 1

/* 上一次建页时的内容区宽度，用来判断是否真的需要重排 */
static int s_built_w = -1;

static void set_scroll(int pos)
{
    RECT rc;
    GetClientRect(g_app.hcontent, &rc);
    int maxscroll = g_app.page_h - rc.bottom;
    if (maxscroll < 0) maxscroll = 0;
    if (pos < 0) pos = 0;
    if (pos > maxscroll) pos = maxscroll;

    g_app.scroll_y = pos;

    SCROLLINFO si;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_POS;
    si.nPos = pos;
    SetScrollInfo(g_app.hcontent, SB_VERT, &si, TRUE);
    if (g_app.hpage)
        SetWindowPos(g_app.hpage, NULL, 0, -pos, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
}

/* 只改高度时不需要重建控件，刷新滚动条范围就够了 */
static void sync_scroll(void)
{
    if (!g_app.hpage) return;
    RECT rc;
    GetClientRect(g_app.hcontent, &rc);
    int need = g_app.page_h > rc.bottom ? g_app.page_h : rc.bottom;

    SCROLLINFO si;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = need - 1;
    si.nPage = (UINT)rc.bottom;
    si.nPos = g_app.scroll_y;
    SetScrollInfo(g_app.hcontent, SB_VERT, &si, TRUE);
    ShowScrollBar(g_app.hcontent, SB_VERT, need > rc.bottom);
}

/* 内容区宽度变了就按新宽度重建一遍页面。
   ui_refresh() 内部会先 ui_commit()，正在编辑的内容不会丢。 */
static void reflow(void)
{
    if (!g_app.hpage) return;

    RECT rc;
    GetClientRect(g_app.hcontent, &rc);
    if (rc.right == s_built_w) {
        sync_scroll();
        return;
    }

    int keep = g_app.scroll_y;
    ui_refresh();
    set_scroll(keep);
}

/* ------------------------------------------------------------------ */
/* 视图切换                                                           */
/* ------------------------------------------------------------------ */

void ui_switch_view(int view)
{
    if (view < 0 || view >= PS_VIEW_COUNT) return;
    if (!g_app.save) {
        if (view != PS_VIEW_OVERVIEW) {
            ui_status(L"请先打开一个存档文件（顶栏左侧按钮，或把文件拖进来）", 2);
            return;
        }
    }
    g_app.view = view;

    ui_commit();

    /* 用实际差异修正 dirty，避免"点一下输入框就算改过"的误报 */
    if (g_app.save) g_app.dirty = (ui_diff_count() > 0);

    ui_clear_ctrls(&g_app);
    g_ncards = 0;

    if (g_app.save) {
        wchar_t st[256];
        swprintf(st, 256, L"%d 首曲目  ·  %d 个 Key  ·  %d 个条目",
                 g_app.save->rec.nrecords, g_app.save->keys.nkeys, PS_NENTRY);
        ui_status(st, 0);
    }

    RECT crc;
    GetClientRect(g_app.hcontent, &crc);
    int vw = crc.right > 100 ? crc.right : 1080;
    int vh = crc.bottom > 100 ? crc.bottom : 560;

    g_app.page_h = vh;
    g_app.scroll_y = 0;
    g_app.hpage = CreateWindowExW(WS_EX_CONTROLPARENT, L"PhiPage", L"",
        WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN,
        0, 0, vw, vh, g_app.hcontent, NULL, GetModuleHandleW(NULL), NULL);

    switch (view) {
    case PS_VIEW_OVERVIEW: view_overview_build(&g_app); break;
    case PS_VIEW_STORY:    view_story_build(&g_app); break;
    case PS_VIEW_CHAPTERS: view_chapters_build(&g_app); break;
    case PS_VIEW_RECORDS:  view_records_build(&g_app); break;
    case PS_VIEW_MONEY:    view_money_build(&g_app); break;
    case PS_VIEW_KEYS:     view_keys_build(&g_app); break;
    case PS_VIEW_SETTINGS: view_settings_build(&g_app); break;
    case PS_VIEW_PROFILE:  view_profile_build(&g_app); break;
    case PS_VIEW_RAW:      view_raw_build(&g_app); break;
    case PS_VIEW_DIFF:     view_diff_build(&g_app); break;
    }

    int need = g_app.page_h > vh ? g_app.page_h : vh;
    if (g_app.hpage) {
        SetWindowPos(g_app.hpage, NULL, 0, 0, vw, need, SWP_NOZORDER);
        ShowWindow(g_app.hpage, SW_SHOW);
    }
    SCROLLINFO si;
    memset(&si, 0, sizeof(si));
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    si.nMin = 0;
    si.nMax = need - 1;
    si.nPage = (UINT)vh;
    si.nPos = 0;
    SetScrollInfo(g_app.hcontent, SB_VERT, &si, TRUE);
    ShowScrollBar(g_app.hcontent, SB_VERT, need > vh);

    s_built_w = vw;

    InvalidateRect(g_app.hwnd, NULL, TRUE);
}

void ui_refresh(void)
{
    ui_switch_view(g_app.view);
}

/* 重建页面但保留滚动位置。设置页底部的「曲库」卡片导入/退回后刷新用它，
   否则页面会跳回顶部。 */
void ui_refresh_keep_scroll(void)
{
    int keep = g_app.scroll_y;
    ui_switch_view(g_app.view);
    set_scroll(keep);
}

/* ------------------------------------------------------------------ */
/* 文件 IO                                                            */
/* ------------------------------------------------------------------ */

static uint8_t *read_file_w(const wchar_t *path, size_t *out_len)
{
    HANDLE fh = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(fh, &sz) || sz.QuadPart <= 0) { CloseHandle(fh); return NULL; }
    uint8_t *buf = (uint8_t *)malloc((size_t)sz.QuadPart);
    if (!buf) { CloseHandle(fh); return NULL; }
    DWORD got = 0;
    BOOL ok = ReadFile(fh, buf, (DWORD)sz.QuadPart, &got, NULL);
    CloseHandle(fh);
    if (!ok) { free(buf); return NULL; }
    *out_len = got;
    return buf;
}

static int write_file_w(const wchar_t *path, const void *data, size_t len)
{
    HANDLE fh = CreateFileW(path, GENERIC_WRITE, 0, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (fh == INVALID_HANDLE_VALUE) return -1;
    DWORD wr = 0;
    BOOL ok = WriteFile(fh, data, (DWORD)len, &wr, NULL);
    CloseHandle(fh);
    return (ok && wr == len) ? 0 : -1;
}

static void base_name_w(const wchar_t *path, wchar_t *out, int n)
{
    const wchar_t *p = wcsrchr(path, L'\\');
    if (!p) p = wcsrchr(path, L'/');
    p = p ? p + 1 : path;
    wcsncpy(out, p, n - 1);
    out[n - 1] = 0;
}

/* ------------------------------------------------------------------ */
/* 文件操作                                                           */
/* ------------------------------------------------------------------ */

static void do_open(const wchar_t *path)
{
    ui_commit();

    size_t flen = 0;
    uint8_t *fdata = read_file_w(path, &flen);
    if (!fdata) {
        ui_status(L"打开失败：文件不存在或无法读取", 2);
        MessageBoxW(g_app.hwnd, L"文件不存在，或者没有读取权限。", L"打开失败", MB_ICONERROR);
        return;
    }

    wchar_t wbase[MAX_PATH];
    base_name_w(path, wbase, MAX_PATH);
    char ub[MAX_PATH * 3];
    w_to_u8(wbase, ub, sizeof(ub));

    ps_save *s = ps_save_open(fdata, flen, ub);
    free(fdata);
    if (!s) { ui_status(L"打开失败：内存不足", 2); return; }

    if (g_app.save) ps_save_free(g_app.save);
    g_app.save = s;
    wcsncpy(g_app.path, path, MAX_PATH - 1);
    g_app.has_path = 1;
    g_app.dirty = 0;

    if (s->nwarnings > 0 && s->rec.nrecords == 0 && s->keys.nkeys == 0) {
        wchar_t msg[700], w1[512];
        u8_to_w(s->warnings[0], w1, 512);
        swprintf(msg, 700, L"这个文件看起来不是 Phigros 云存档：\n\n%s", w1);
        MessageBoxW(g_app.hwnd, msg, L"格式可能不对", MB_ICONWARNING);
    }

    ui_switch_view(PS_VIEW_OVERVIEW);

    wchar_t st[400];
    swprintf(st, 400, L"已载入 %s  ·  %.1f KB", wbase, (double)s->original_len / 1024.0);
    ui_status(st, 1);
}

static void cmd_open(void)
{
    wchar_t path[MAX_PATH] = L"";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_app.hwnd;
    ofn.lpstrFilter = L"Phigros 云存档 (*.dat)\0*.dat\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle = L"打开 game_record.dat";
    if (GetOpenFileNameW(&ofn)) do_open(path);
}

static void cmd_save_as(void)
{
    if (!g_app.save) { ui_status(L"还没有打开存档", 2); return; }
    ui_commit();

    wchar_t path[MAX_PATH];
    wcscpy(path, g_app.has_path ? g_app.path : L"game_record.dat");

    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_app.hwnd;
    ofn.lpstrFilter = L"Phigros 云存档 (*.dat)\0*.dat\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"导出存档";
    ofn.lpstrDefExt = L"dat";
    if (!GetSaveFileNameW(&ofn)) return;

    uint8_t *outbuf = NULL;
    size_t outlen = 0;
    if (ps_save_build(g_app.save, &outbuf, &outlen) != 0) {
        ui_status(L"导出失败：打包出错", 2);
        return;
    }
    int rc = write_file_w(path, outbuf, outlen);
    free(outbuf);
    if (rc != 0) {
        ui_status(L"导出失败：无法写入文件", 2);
        MessageBoxW(g_app.hwnd, L"写入失败，目标文件可能被占用。", L"导出失败", MB_ICONERROR);
        return;
    }

    g_app.dirty = 0;
    wcsncpy(g_app.path, path, MAX_PATH - 1);
    g_app.has_path = 1;

    wchar_t bn[MAX_PATH];
    base_name_w(path, bn, MAX_PATH);
    wchar_t st[400];
    swprintf(st, 400, L"已导出到 %s", bn);
    ui_status(st, 1);
    InvalidateRect(g_app.hwnd, NULL, TRUE);
}

void ui_export_show(HWND owner)
{
    (void)owner;
    cmd_save_as();
}

static void cmd_backup(void)
{
    if (!g_app.save || !g_app.save->original) {
        ui_status(L"没有可备份的原始数据", 2);
        return;
    }

    wchar_t path[MAX_PATH];
    wcscpy(path, L"original_game_record.dat");

    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_app.hwnd;
    ofn.lpstrFilter = L"Phigros 云存档 (*.dat)\0*.dat\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"保存原始备份";
    ofn.lpstrDefExt = L"dat";
    if (!GetSaveFileNameW(&ofn)) return;

    if (write_file_w(path, g_app.save->original, g_app.save->original_len) != 0) {
        ui_status(L"备份失败", 2);
        return;
    }
    ui_status(L"原始备份已保存（未修改的原始字节）", 1);
}

/* ------------------------------------------------------------------ */
/* 主窗口                                                             */
/* ------------------------------------------------------------------ */

static LRESULT CALLBACK MainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE: {
        g_app.hwnd = h;

        g_app.hcontent = CreateWindowExW(0, L"PhiContent", L"",
            WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_VSCROLL,
            0, 0, 10, 10, h, NULL, GetModuleHandleW(NULL), NULL);

        g_app.hstatus = CreateWindowExW(0, L"PhiStatus", L"",
            WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, h, NULL,
            GetModuleHandleW(NULL), NULL);

        ui_status(L"就绪  ·  打开一个 game_record.dat 开始", 0);
        layout(&g_app);
        ui_switch_view(PS_VIEW_OVERVIEW);
        return 0;
    }

    case WM_SIZE:
        layout(&g_app);
        /* 拖动过程中不断触发，等停下来再重排，避免边拖边重建控件 */
        SetTimer(h, TIMER_REFLOW, 120, NULL);
        return 0;

    case WM_TIMER:
        if (wp == TIMER_REFLOW) {
            KillTimer(h, TIMER_REFLOW);
            reflow();
            return 0;
        }
        break;

    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)lp;
        mm->ptMinTrackSize.x = 900;
        mm->ptMinTrackSize.y = 640;
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paint_chrome(dc);
        EndPaint(h, &ps);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        int hot = -1;
        int tw = tab_w();
        if (y >= PS_TOP_H && y < PS_TOP_H + PS_TAB_H) {
            int i = x / tw;
            if (i >= 0 && i < PS_VIEW_COUNT) hot = i;
        } else if (y < PS_TOP_H) {
            for (int i = 0; i < TOP_BTN_COUNT; i++) {
                RECT r = top_btn_rect(i);
                if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
                    hot = 100 + i;
                    break;
                }
            }
        }
        if (hot != s_hot) {
            s_hot = hot;
            InvalidateRect(h, NULL, TRUE);
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = h;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            SetCursor(LoadCursorW(NULL, hot >= 0 ? IDC_HAND : IDC_ARROW));
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        if (s_hot != -1) { s_hot = -1; InvalidateRect(h, NULL, TRUE); }
        SetCursor(LoadCursorW(NULL, IDC_ARROW));
        return 0;

    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        int tw = tab_w();
        if (y >= PS_TOP_H && y < PS_TOP_H + PS_TAB_H) {
            int i = x / tw;
            if (i >= 0 && i < PS_VIEW_COUNT) ui_switch_view(i);
            return 0;
        }
        if (y < PS_TOP_H) {
            for (int i = 0; i < TOP_BTN_COUNT; i++) {
                RECT r = top_btn_rect(i);
                if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) {
                    switch (i) {
                    case BTN_OPEN:   cmd_open(); break;
                    case BTN_CLOUD:  ui_login_show(h); break;
                    case BTN_UP:     ui_upload_show(h); break;
                    case BTN_BACKUP: cmd_backup(); break;
                    default:         cmd_save_as(); break;
                    }
                    return 0;
                }
            }
        }
        return 0;
    }

    case WM_COMMAND: {
        int id = LOWORD(wp);
        int code = HIWORD(wp);
        /* EN_CHANGE 不能漏：成绩页的曲名筛选框靠它实时过滤 */
        if (code == BN_CLICKED || code == EN_CHANGE || code == EN_KILLFOCUS ||
            code == CBN_SELCHANGE)
            view_on_command(&g_app, id, code, (HWND)lp);
        return 0;
    }

    case WM_NOTIFY:
        view_on_notify(&g_app, (NMHDR *)lp);
        return 0;

    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        wchar_t path[MAX_PATH];
        if (DragQueryFileW(drop, 0, path, MAX_PATH)) do_open(path);
        DragFinish(drop);
        return 0;
    }

    case WM_CLOSE:
        if (g_app.dirty) {
            int r = MessageBoxW(h, L"当前有未保存的修改，确定退出吗？",
                                L"PhiSave", MB_YESNO | MB_ICONQUESTION);
            if (r != IDYES) return 0;
        }
        DestroyWindow(h);
        return 0;

    case WM_DESTROY:
        if (g_app.save) ps_save_free(g_app.save);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* 入口                                                               */
/* ------------------------------------------------------------------ */

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmdline, int show)
{
    (void)prev; (void)cmdline;

    INITCOMMONCONTROLSEX icc;
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_LISTVIEW_CLASSES | ICC_STANDARD_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icc);

    th_init();
    ps_meta_reload();      /* 有导入的曲库缓存就优先用它 */
    ps_taptap_set_debug(1);
    s_bg = CreateSolidBrush(C_BG);

    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"PhiSaveMain";
    RegisterClassExW(&wc);

    wc.lpfnWndProc = PageProc;
    wc.lpszClassName = L"PhiPage";
    wc.hbrBackground = NULL;
    RegisterClassExW(&wc);

    wc.lpfnWndProc = ContentProc;
    wc.lpszClassName = L"PhiContent";
    RegisterClassExW(&wc);

    wc.lpfnWndProc = StatusProc;
    wc.lpszClassName = L"PhiStatus";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, L"PhiSaveMain",
        L"PhiSave · Phigros 存档工坊  v" PS_VERSION_W,
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1080, 740,
        NULL, NULL, inst, NULL);
    if (!hwnd) return 1;

    DragAcceptFiles(hwnd, TRUE);
    ShowWindow(hwnd, show);
    UpdateWindow(hwnd);

    int argc = 0;
    LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv) {
        if (argc > 1) {
            wchar_t full[MAX_PATH];
            if (GetFullPathNameW(argv[1], MAX_PATH, full, NULL)) do_open(full);
        }
        LocalFree(argv);
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN && (GetKeyState(VK_CONTROL) & 0x8000)) {
            if (msg.wParam == 'O') { cmd_open(); continue; }
            if (msg.wParam == 'S') { cmd_save_as(); continue; }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (s_bg) DeleteObject(s_bg);
    th_done();
    return 0;
}
