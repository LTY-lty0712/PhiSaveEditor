/* ui_login.c - TapTap 授权对话框 + 云存档下载 */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "pscloud.h"
#include "pshttp.h"
#include "pstaptap.h"
#include "theme.h"
#include "ui.h"

#define WM_LOGIN_CODE    (WM_APP + 10)
#define WM_LOGIN_STATUS  (WM_APP + 11)
#define WM_LOGIN_DONE    (WM_APP + 12)
#define WM_LOGIN_FAIL    (WM_APP + 13)
#define WM_LOGIN_EMPTY   (WM_APP + 14)   /* 登录成功但账号没有云端存档 */

#define DLG_W 460
#define DLG_H 348

typedef struct {
    HWND hwnd;
    HWND owner;
    ps_tap_code code;
    volatile int stop;
    volatile LONG state;     /* 0 申请中 1 等待授权 2 换取中 3 下载中 4 失败 */
    char session[256];
    char nick[128];
    unsigned char *save_data;
    size_t save_len;
    char err[512];
    int has_code;
    int hot;                 /* 0 无 1 打开浏览器 2 复制 3 取消 */
    int intl;                /* 国际服开关 */
    ps_cloud_meta meta;      /* 下载时记录的云端信息，上传要用 */
    HFONT f_mono;
} login_ctx;

/* 供外部使用的登录结果 */
char g_cloud_session[256];
char g_cloud_nick[128];
int g_cloud_intl = 0;
ps_cloud_meta g_cloud_meta;

static login_ctx g_login;
static int g_login_running = 0;

/* ------------------------------------------------------------------ */
/* 线程                                                               */
/* ------------------------------------------------------------------ */

static void post_fail(const char *msg)
{
    size_t n = strlen(msg) + 1;
    char *p = (char *)malloc(n);
    if (!p) return;
    memcpy(p, msg, n);
    PostMessageW(g_login.hwnd, WM_LOGIN_FAIL, 0, (LPARAM)p);
}

static DWORD WINAPI LoginThread(LPVOID param)
{
    login_ctx *c = (login_ctx *)param;
    char err[512] = "";

    if (ps_tap_request_code(&c->code, c->intl, err, sizeof(err)) != 0) {
        post_fail(err[0] ? err : "申请授权码失败");
        return 0;
    }
    PostMessageW(c->hwnd, WM_LOGIN_CODE, 0, 0);

    char token[8192];
    time_t deadline = time((time_t *)0) + c->code.expires_in;
    int interval = c->code.interval;

    for (;;) {
        if (c->stop) return 0;
        if (time((time_t *)0) >= deadline) {
            post_fail("等待授权超时（5 分钟），请重新登录");
            return 0;
        }

        int r = ps_tap_poll_once(&c->code, token, sizeof(token), err, sizeof(err));
        if (r == 0) break;
        if (r < 0) {
            post_fail(err[0] ? err : "授权失败");
            return 0;
        }
        for (int i = 0; i < interval * 10 && !c->stop; i++) Sleep(100);
    }
    if (c->stop) return 0;

    InterlockedExchange(&c->state, 2);
    PostMessageW(c->hwnd, WM_LOGIN_STATUS, 2, 0);

    char session[256] = "", nick[128] = "";
    if (ps_tap_session(token, c->intl, session, sizeof(session), nick, sizeof(nick),
                       err, sizeof(err)) != 0) {
        post_fail(err[0] ? err : "换取凭证失败");
        return 0;
    }
    strncpy(c->session, session, sizeof(c->session) - 1);
    strncpy(c->nick, nick, sizeof(c->nick) - 1);

    InterlockedExchange(&c->state, 3);
    PostMessageW(c->hwnd, WM_LOGIN_STATUS, 3, 0);

    unsigned char *data = NULL;
    size_t len = 0;
    int dl = ps_cloud_download(session, c->intl, &data, &len, &c->meta,
                               nick, sizeof(nick), err, sizeof(err));
    if (dl < 0) {
        post_fail(err[0] ? err : "下载云存档失败");
        return 0;
    }
    if (dl == 1) {
        /* 账号还没有云端存档：保留会话，等用户点上传时新建一条 */
        if (c->stop) return 0;
        PostMessageW(c->hwnd, WM_LOGIN_EMPTY, 0, 0);
        return 0;
    }

    c->save_data = data;
    c->save_len = len;
    if (c->stop) { free(data); return 0; }

    PostMessageW(c->hwnd, WM_LOGIN_DONE, 0, 0);
    return 0;
}

/* ------------------------------------------------------------------ */
/* 绘制                                                               */
/* ------------------------------------------------------------------ */

static void draw_login(HWND h, HDC dc)
{
    login_ctx *c = &g_login;
    RECT rc;
    GetClientRect(h, &rc);

    HBRUSH bg = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);

    int pad = 24;
    int w = rc.right;

    th_text(dc, pad, 20, w - 2 * pad, 30, L"连接 TapTap 账号", th_f_title, C_TEXT,
            DT_LEFT | DT_SINGLELINE);

    th_text(dc, pad, 52, w - 2 * pad - 96, 20,
            L"登录后直接下载云端存档，改完再传回去", th_f_small, C_SUB,
            DT_LEFT | DT_SINGLELINE);

    /* 国际服开关 */
    {
        RECT cb = { rc.right - pad - 84, 52, rc.right - pad, 72 };
        int on = c->intl;
        th_round(dc, cb.left, cb.top + 1, 14, 14, 4,
                 on ? RGB(70, 120, 220) : RGB(255, 255, 255),
                 on ? RGB(70, 120, 220) : RGB(200, 206, 216));
        if (on) {
            HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
            HGDIOBJ o = SelectObject(dc, pen);
            MoveToEx(dc, cb.left + 3, cb.top + 8, NULL);
            LineTo(dc, cb.left + 6, cb.top + 11);
            LineTo(dc, cb.left + 11, cb.top + 4);
            SelectObject(dc, o);
            DeleteObject(pen);
        }
        th_text(dc, cb.left + 19, cb.top - 2, 70, 20, L"国际服", th_f_small,
                c->state == 0 ? C_TEXT : C_SUB, DT_LEFT | DT_SINGLELINE);
    }

    th_hline(dc, pad, 82, w - 2 * pad, C_LINE);

    LONG state = c->state;

    if (state >= 4) {
        /* 失败 */
        th_icon(dc, pad, 106, 20, IC_INFO, C_BAD);
        th_text(dc, pad + 30, 100, w - 2 * pad - 30, 30, L"连接失败", th_f_num, C_BAD,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        th_text(dc, pad, 140, w - 2 * pad, 90, c->err[0] ? L"" : L"未知错误",
                th_f_body, C_TEXT, DT_LEFT | DT_WORDBREAK);
        if (c->err[0]) {
            wchar_t we[512];
            u8_to_w(c->err, we, 512);
            th_text(dc, pad, 140, w - 2 * pad, 90, we, th_f_body, C_TEXT,
                    DT_LEFT | DT_WORDBREAK);
        }
    } else if (state == 3) {
        th_icon(dc, pad, 106, 20, IC_STAR, C_OK);
        th_text(dc, pad + 30, 100, w - 2 * pad - 30, 30, L"正在下载云存档...", th_f_num, C_TEXT,
                DT_LEFT | DT_VCENTER | DT_SINGLELINE);
        wchar_t wn[256];
        u8_to_w(c->nick, wn, 256);
        th_text(dc, pad, 142, w - 2 * pad, 24, wn, th_f_body, C_SUB,
                DT_LEFT | DT_SINGLELINE);
    } else if (state == 2) {
        th_icon(dc, pad, 106, 20, IC_STAR, RGB(120, 140, 200));
        th_text(dc, pad + 30, 100, w - 2 * pad - 30, 30, L"授权成功，正在换取凭证...",
                th_f_num, C_TEXT, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    } else if (state == 0) {
        th_text(dc, pad, 106, w - 2 * pad, 30, L"正在申请授权码...", th_f_num, C_TEXT,
                DT_LEFT | DT_SINGLELINE);
    } else {
        /* 等待授权 */
        th_text(dc, pad, 104, w - 2 * pad, 22,
                L"1. 浏览器会打开授权页（没弹出就点下面的按钮）",
                th_f_body, C_TEXT, DT_LEFT | DT_SINGLELINE);
        th_text(dc, pad, 128, w - 2 * pad, 22,
                L"2. 在页面里输入下面的授权码",
                th_f_body, C_TEXT, DT_LEFT | DT_SINGLELINE);
        th_text(dc, pad, 152, w - 2 * pad, 22,
                L"3. 用 TapTap 账号登录并点确认",
                th_f_body, C_TEXT, DT_LEFT | DT_SINGLELINE);

        /* 授权码大字 */
        int boxy = 186;
        th_round(dc, pad, boxy, w - 2 * pad, 56, 8, RGB(246, 247, 250), RGB(232, 235, 240));
        wchar_t wcode[64];
        u8_to_w(c->code.user_code, wcode, 64);
        if (c->f_mono) SelectObject(dc, c->f_mono);
        th_text(dc, pad, boxy + 2, w - 2 * pad, 52, wcode, c->f_mono,
                RGB(40, 44, 54), DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    /* 按钮行 */
    int by = rc.bottom - 56;
    RECT b1 = { pad, by, pad + 132, by + 34 };
    RECT b2 = { pad + 142, by, pad + 274, by + 34 };
    RECT b3 = { rc.right - pad - 88, by, rc.right - pad, by + 34 };

    if (state == 1 && c->has_code) {
        th_button(dc, b1, L"打开浏览器", th_f_body, 1, c->hot == 1 ? 1 : 0);
        th_button(dc, b2, L"复制授权码", th_f_body, 0, c->hot == 2 ? 1 : 0);
        th_button(dc, b3, L"取消", th_f_body, 0, c->hot == 3 ? 1 : 0);
    } else if (state >= 4) {
        RECT bs = { rc.right - pad - 88, by, rc.right - pad, by + 34 };
        th_button(dc, bs, L"关闭", th_f_body, 1, c->hot == 3 ? 1 : 0);
    } else {
        th_button(dc, b3, L"取消", th_f_body, 0, c->hot == 3 ? 1 : 0);
    }
}

/* ------------------------------------------------------------------ */
/* 窗口过程                                                           */
/* ------------------------------------------------------------------ */

static void finish_success(void)
{
    login_ctx *c = &g_login;

    strncpy(g_cloud_session, c->session, sizeof(g_cloud_session) - 1);
    strncpy(g_cloud_nick, c->nick, sizeof(g_cloud_nick) - 1);
    g_cloud_intl = c->intl;
    g_cloud_meta = c->meta;

    if (c->save_data && c->save_len > 0) {
        ps_save *s = ps_save_open(c->save_data, c->save_len, "game_record.dat");
        if (s) {
            if (g_app.save) ps_save_free(g_app.save);
            g_app.save = s;
            /* 记住云端这份存档的规模：编辑永远不会改变曲目数/Key 数，
               如果上传时对不上，说明打开的不是同一份存档 */
            g_cloud_meta.song_count = s->rec.nrecords;
            g_cloud_meta.key_count = s->keys.nkeys;
            g_app.has_path = 0;
            g_app.path[0] = 0;
            g_app.dirty = 0;
            g_app.cloud_ready = 1;
            ui_switch_view(PS_VIEW_OVERVIEW);

            wchar_t wn[256], st[512], wup[64] = L"";
            u8_to_w(c->nick, wn, 256);
            if (c->meta.updated_at[0]) {
                /* 2026-12-06T07:31:28.716Z → 12-06 15:31（本地） */
                int y, mo, d, hh, mm;
                if (sscanf(c->meta.updated_at, "%d-%d-%dT%d:%d:", &y, &mo, &d, &hh, &mm) == 5) {
                    int lh = hh + 8;
                    if (lh >= 24) lh -= 24;
                    swprintf(wup, 64, L"%02d-%02d %02d:%02d", mo, d, lh, mm);
                }
            }
            swprintf(st, 512, L"已从云端载入 %s 的存档  ·  云端更新于 %s  ·  %.1f KB",
                     wn, wup[0] ? wup : L"未知", (double)c->save_len / 1024.0);
            ui_status(st, 1);
        } else {
            ui_status(L"云端存档解析失败", 2);
        }
        free(c->save_data);
        c->save_data = NULL;
        c->save_len = 0;
    }
}

/* 登录成功但账号没有云端存档：不覆盖当前打开的本地存档，只记住会话与账号 id，
   之后点上传会用当前存档新建一条云端记录。 */
static void finish_empty(void)
{
    login_ctx *c = &g_login;

    strncpy(g_cloud_session, c->session, sizeof(g_cloud_session) - 1);
    g_cloud_session[sizeof(g_cloud_session) - 1] = 0;
    strncpy(g_cloud_nick, c->nick, sizeof(g_cloud_nick) - 1);
    g_cloud_nick[sizeof(g_cloud_nick) - 1] = 0;
    g_cloud_intl = c->intl;
    g_cloud_meta = c->meta;            /* save_object_id 为空 → 上传走新建 */
    g_cloud_meta.save_object_id[0] = 0;
    g_cloud_meta.n_save_ids = 0;
    g_cloud_meta.song_count = 0;
    g_cloud_meta.key_count = 0;
    g_app.cloud_ready = 1;

    if (g_app.save) ui_refresh_keep_scroll();
    if (g_app.save)
        ui_status(L"已连接账号，云端还没有存档记录  ·  点 ↑ 上传当前存档即可新建一条", 1);
    else
        ui_status(L"已连接账号，云端还没有存档记录  ·  先打开一份存档再点上传", 1);
}

static void close_login(HWND h)
{
    g_login.stop = 1;
    DestroyWindow(h);
}

static LRESULT CALLBACK LoginProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    login_ctx *c = &g_login;

    switch (msg) {
    case WM_CREATE:
        c->hwnd = h;
        c->f_mono = CreateFontW(-30, 0, 0, 0, FW_BOLD, 0, 0, 0,
            DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            FIXED_PITCH | FF_MODERN, L"Consolas");
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        draw_login(h, dc);
        EndPaint(h, &ps);
        return 0;
    }

    case WM_LOGIN_CODE:
        c->has_code = 1;
        InterlockedExchange(&c->state, 1);
        InvalidateRect(h, NULL, TRUE);
        /* 自动打开浏览器 */
        {
            wchar_t wurl[512];
            u8_to_w(c->code.qr_url[0] ? c->code.qr_url : c->code.verify_url, wurl, 512);
            ShellExecuteW(NULL, L"open", wurl, NULL, NULL, SW_SHOWNORMAL);
        }
        return 0;

    case WM_LOGIN_STATUS:
        InvalidateRect(h, NULL, TRUE);
        return 0;

    case WM_LOGIN_DONE:
        finish_success();
        close_login(h);
        return 0;

    case WM_LOGIN_EMPTY:
        finish_empty();
        close_login(h);
        return 0;

    case WM_LOGIN_FAIL: {
        char *err = (char *)lp;
        if (err) {
            strncpy(c->err, err, sizeof(c->err) - 1);
            free(err);
        }
        InterlockedExchange(&c->state, 4);
        InvalidateRect(h, NULL, TRUE);
        return 0;
    }

    case WM_LBUTTONUP: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        int by = rc.bottom - 56;
        int state = (int)c->state;

        /* 国际服开关：只允许在还没开始等待前切换 */
        if (y >= 52 && y < 74 && x >= rc.right - 24 - 84 && x < rc.right - 24) {
            if (c->state == 0) {
                c->intl = !c->intl;
                InvalidateRect(h, NULL, TRUE);
            }
            return 0;
        }

        if (y >= by && y < by + 34) {
            if (state == 1 && c->has_code) {
                if (x >= 24 && x < 156) {
                    wchar_t wurl[512];
                    u8_to_w(c->code.qr_url[0] ? c->code.qr_url : c->code.verify_url, wurl, 512);
                    ShellExecuteW(NULL, L"open", wurl, NULL, NULL, SW_SHOWNORMAL);
                    return 0;
                }
                if (x >= 166 && x < 298) {
                    wchar_t wcode[64];
                    u8_to_w(c->code.user_code, wcode, 64);
                    if (OpenClipboard(h)) {
                        EmptyClipboard();
                        size_t n = (wcslen(wcode) + 1) * sizeof(wchar_t);
                        HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, n);
                        if (mem) {
                            void *p = GlobalLock(mem);
                            if (p) {
                                memcpy(p, wcode, n);
                                GlobalUnlock(mem);
                                SetClipboardData(CF_UNICODETEXT, mem);
                            }
                        }
                        CloseClipboard();
                    }
                }
            }
            if (x >= rc.right - 24 - 88 && x < rc.right - 24) {
                close_login(h);
                return 0;
            }
        }
        return 0;
    }

    case WM_MOUSEMOVE: {
        int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
        RECT rc;
        GetClientRect(h, &rc);
        int by = rc.bottom - 56;
        int hot = 0;
        if (y >= by && y < by + 34) {
            if (x >= 24 && x < 156) hot = 1;
            else if (x >= 166 && x < 298) hot = 2;
            else if (x >= rc.right - 24 - 88 && x < rc.right - 24) hot = 3;
        }
        if (hot != c->hot) {
            c->hot = hot;
            InvalidateRect(h, NULL, TRUE);
            TRACKMOUSEEVENT tme;
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = h;
            tme.dwHoverTime = 0;
            TrackMouseEvent(&tme);
            SetCursor(LoadCursorW(NULL, hot ? IDC_HAND : IDC_ARROW));
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        if (c->hot) { c->hot = 0; InvalidateRect(h, NULL, TRUE); }
        SetCursor(LoadCursorW(NULL, IDC_ARROW));
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_CLOSE:
        close_login(h);
        return 0;

    case WM_DESTROY:
        if (c->f_mono) { DeleteObject(c->f_mono); c->f_mono = NULL; }
        g_login_running = 0;
        EnableWindow(c->owner, TRUE);
        SetForegroundWindow(c->owner);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

/* ------------------------------------------------------------------ */
/* 对外入口                                                           */
/* ------------------------------------------------------------------ */

void ui_login_show(HWND owner)
{
    if (g_login_running) {
        if (g_login.hwnd && IsWindow(g_login.hwnd)) SetForegroundWindow(g_login.hwnd);
        return;
    }

    static int reg = 0;
    if (!reg) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = LoginProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = L"PhiLogin";
        RegisterClassExW(&wc);
        reg = 1;
    }

    memset(&g_login, 0, sizeof(g_login));
    g_login.owner = owner;
    g_login.state = 0;

    RECT orc;
    GetWindowRect(owner, &orc);
    int x = orc.left + ((orc.right - orc.left) - DLG_W) / 2;
    int y = orc.top + ((orc.bottom - orc.top) - DLG_H) / 2;

    HWND h = CreateWindowExW(WS_EX_DLGMODALFRAME,
        L"PhiLogin", L"PhiSave  ·  云端存档",
        WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, DLG_W, DLG_H, owner, NULL, GetModuleHandleW(NULL), NULL);
    if (!h) return;

    g_login.hwnd = h;
    g_login_running = 1;
    EnableWindow(owner, FALSE);

    ShowWindow(h, SW_SHOW);
    UpdateWindow(h);

    HANDLE th = CreateThread(NULL, 0, LoginThread, &g_login, 0, NULL);
    if (th) CloseHandle(th);
    else {
        g_login.stop = 1;
        PostMessageW(h, WM_LOGIN_FAIL, 0, 0);
    }
}


/* ------------------------------------------------------------------ */
/* 上传                                                               */
/* ------------------------------------------------------------------ */

#include "pscloud.h"

void ui_upload_show(HWND owner)
{
    if (!g_app.save) {
        ui_status(L"还没有打开存档", 2);
        return;
    }
    if (!g_cloud_session[0]) {
        MessageBoxW(owner,
            L"还没有连接云端账号。\n\n请先点顶栏的云图标登录 TapTap 账号。\n"
            L"如果账号里还没有云端存档，登录后会直接用当前存档新建一条。",
            L"需要先登录", MB_ICONINFORMATION);
        return;
    }

    wchar_t wn[256];
    u8_to_w(g_cloud_nick, wn, 256);

    /* 云端还没有记录：这次上传会新建一条，不存在“覆盖别人存档”的问题，
       所以不需要做下面的曲目数 / Key 数一致性检查 */
    int creating = !g_cloud_meta.save_object_id[0];

    /* 关键保护：编辑只会改数值，绝不会改变曲目数或 Key 数。
       数量对不上，说明当前打开的不是当初从云端下载的那份存档 —— 拒绝上传，
       否则会把别的存档（比如 demo）覆盖到账号上。 */
    if (!creating && g_cloud_meta.key_count > 0 &&
        (g_app.save->keys.nkeys != g_cloud_meta.key_count ||
         g_app.save->rec.nrecords != g_cloud_meta.song_count)) {
        wchar_t m2[900];
        swprintf(m2, 900,
            L"已阻止上传 —— 当前打开的不是云端那份存档。\n\n"
            L"云端记录：%d 首曲目 · %d 个 Key\n"
            L"当前打开：%d 首曲目 · %d 个 Key\n\n"
            L"编辑只会改数值，不会改变曲目数和 Key 数。两者不一致，"
            L"说明你现在打开的是另一个文件（很可能是 samples 里的演示存档）。\n\n"
            L"请先点顶栏云图标「登录 → 下载」，在下载回来的存档上修改，再上传。",
            g_cloud_meta.song_count, g_cloud_meta.key_count,
            g_app.save->rec.nrecords, g_app.save->keys.nkeys);
        MessageBoxW(owner, m2, L"存档不匹配", MB_ICONERROR);
        ui_status(L"上传已阻止：当前存档与云端不是同一份", 2);
        return;
    }

    wchar_t msg[900];
    if (creating) {
        swprintf(msg, 900,
            L"云端目前没有你的存档记录，确定用当前存档新建一条吗？\n\n"
            L"账号：%s%s\n"
            L"内容：%d 首曲目 · %d 个 Key\n"
            L"新建后这条记录就成为你的云存档，之后上传都会更新它。\n\n"
            L"上传后需要在游戏内「同步云存档」才会生效。",
            wn, g_cloud_intl ? L"（国际服）" : L"",
            g_app.save->rec.nrecords, g_app.save->keys.nkeys);
        if (MessageBoxW(owner, msg, L"确认新建云端存档", MB_YESNO | MB_ICONWARNING) != IDYES)
            return;
    } else {
        swprintf(msg, 900,
            L"确定把当前存档上传到云端吗？\n\n"
            L"账号：%s%s\n"
            L"内容：%d 首曲目 · %d 个 Key\n"
            L"这会覆盖云端的现有进度，且无法撤销。\n\n"
            L"上传后需要在游戏内「同步云存档」才会生效。",
            wn, g_cloud_intl ? L"（国际服）" : L"",
            g_app.save->rec.nrecords, g_app.save->keys.nkeys);
        if (MessageBoxW(owner, msg, L"确认上传", MB_YESNO | MB_ICONWARNING) != IDYES)
            return;
    }

    ui_commit();

    HCURSOR old = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    ui_status(L"正在上传到云端...", 0);

    uint8_t *blob = NULL;
    size_t blen = 0;
    if (ps_save_build(g_app.save, &blob, &blen) != 0) {
        ui_status(L"打包失败", 2);
        SetCursor(old);
        return;
    }

    char summary[4096];
    if (ps_build_summary_b64(g_cloud_meta.summary_b64, g_app.save,
                             summary, sizeof(summary)) != 0)
        summary[0] = 0;

    char err[512] = "";
    char new_url[1024] = "";
    char new_save_id[64] = "";
    int rc = ps_cloud_upload(g_cloud_session, g_cloud_intl, &g_cloud_meta,
                             blob, blen, summary[0] ? summary : NULL,
                             err, sizeof(err), new_url, sizeof(new_url),
                             new_save_id, sizeof(new_save_id));
    free(blob);
    SetCursor(old);

    if (rc == 0) {
        if (summary[0]) {
            strncpy(g_cloud_meta.summary_b64, summary, sizeof(g_cloud_meta.summary_b64) - 1);
            g_cloud_meta.summary_b64[sizeof(g_cloud_meta.summary_b64) - 1] = 0;
        }
        if (creating && new_save_id[0]) {
            /* 记住新建出来的记录 id：之后再上传就走 PUT 更新这条 */
            strncpy(g_cloud_meta.save_object_id, new_save_id,
                    sizeof(g_cloud_meta.save_object_id) - 1);
            g_cloud_meta.save_object_id[sizeof(g_cloud_meta.save_object_id) - 1] = 0;
            strncpy(g_cloud_meta.save_object_ids[0], new_save_id,
                    sizeof(g_cloud_meta.save_object_ids[0]) - 1);
            g_cloud_meta.save_object_ids[0][sizeof(g_cloud_meta.save_object_ids[0]) - 1] = 0;
            g_cloud_meta.n_save_ids = 1;
            g_cloud_meta.song_count = g_app.save->rec.nrecords;
            g_cloud_meta.key_count = g_app.save->keys.nkeys;
            time_t tnow = time(NULL);
            struct tm tmv;
            gmtime_s(&tmv, &tnow);
            strftime(g_cloud_meta.updated_at, sizeof(g_cloud_meta.updated_at),
                     "%Y-%m-%dT%H:%M:%S.000Z", &tmv);
        }
        g_app.dirty = 0;

        /* 回读校验：把云端刚写的文件拉回来比对 MD5，并解析出云端当前 RKS */
        int verified = 0;
        double cloud_rks = -1.0;
        int cloud_charts = 0, cloud_keys = 0;
        {
            unsigned char *back = NULL;
            size_t blen2 = 0;
            char e2[256] = "";

            /* 直连刚上传的文件地址回读。新文件在 CDN 上可能有几秒延迟，
               失败就重试，别一上来就判"不一致" */
            for (int attempt = 0; attempt < 3 && !back; attempt++) {
                if (!new_url[0]) break;
                if (attempt) Sleep(900);

                ps_http hr;
                if (ps_http_do("GET", new_url, NULL, 0, NULL, NULL, &hr, e2, sizeof(e2)) == 0) {
                    if (hr.status == 200 && hr.len > 0) {
                        back = (unsigned char *)malloc(hr.len);
                        if (back) { memcpy(back, hr.body, hr.len); blen2 = hr.len; }
                    }
                    ps_http_free(&hr);
                }
            }

            if (back) {
                extern void ps_md5_hex(const uint8_t *, size_t, char *);
                char md5a[33], md5b[33];
                ps_md5_hex(blob, blen, md5a);
                ps_md5_hex(back, blen2, md5b);
                verified = (strcmp(md5a, md5b) == 0);

                ps_save *chk = ps_save_open(back, blen2, "cloud_check");
                if (chk) {
                    extern float ps_meta_compute_rks(const void *);
                    cloud_rks = ps_meta_compute_rks(&chk->rec);
                    cloud_charts = chk->rec.nrecords;
                    cloud_keys = chk->keys.nkeys;
                    ps_save_free(chk);
                }
                free(back);
            }
        }

        ui_status(verified
                      ? (creating ? L"已新建云端存档并校验通过  ·  进游戏「同步云存档」即可生效"
                                  : L"已上传并校验通过  ·  进游戏「同步云存档」即可生效")
                      : L"已上传，但回读校验不一致，请重试",
                  verified ? 1 : 2);

        wchar_t m3[1100];
        if (verified)
            swprintf(m3, 1100,
                L"%s，并已把云端文件拉回来比对 MD5 —— 两边完全一致。\n\n"
                L"云端当前内容：RKS %.4f · %d 首曲目 · %d 个 Key\n\n"
                L"接下来：\n"
                L"1. 完全退出游戏（任务管理器结束进程，不要只切后台）\n"
                L"2. 重新进游戏，看到「本地 / 云端」选择时选云端\n"
                L"3. 如果没弹窗，进设置里手动点「云存档 → 下载」\n\n"
                L"关键：进游戏后不要先玩再同步，否则游戏会用本地覆盖云端。",
                creating ? L"云端存档已新建" : L"上传成功",
                cloud_rks, cloud_charts, cloud_keys);
        else
            swprintf(m3, 900,
                L"上传接口返回成功（云端已接受），但回读比对时内容不一致。\n\n"
                L"这不影响云端数据 —— 可以直接进游戏看改动是否生效。\n"
                L"如果游戏里也没变，把 cloud_debug.log 发我。");
        MessageBoxW(owner, m3, verified ? L"上传完成" : L"校验异常",
                    verified ? MB_ICONINFORMATION : MB_ICONWARNING);
    } else {
        wchar_t we[512];
        u8_to_w(err[0] ? err : "未知错误", we, 512);
        ui_status(we, 2);
        wchar_t m2[800];
        swprintf(m2, 800, L"上传失败：\n\n%s", we);
        MessageBoxW(owner, m2, L"上传失败", MB_ICONERROR);
    }
}
