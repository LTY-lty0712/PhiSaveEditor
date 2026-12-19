/* views.c - 视图框架 + 基础信息 / 剧情 / 货币 / 设置 / 资料 */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "pssave.h"
#include "psmeta.h"
#include "theme.h"
#include "ui.h"

/* ------------------------------------------------------------------ */
/* 字段绑定                                                           */
/* ------------------------------------------------------------------ */

enum { BK_INT, BK_FLOAT, BK_STR, BK_BOOL, BK_BITS };

typedef struct {
    int id;
    int kind;
    void *p;
    int aux;
} bind_t;

static bind_t g_binds[192];
static int g_nbind;
static int g_next_id;

void ui_init(void) {}

static void replace_str(char **dst, const char *src)
{
    free(*dst);
    size_t n = strlen(src ? src : "");
    *dst = (char *)malloc(n + 1);
    if (*dst && src) memcpy(*dst, src, n + 1);
    else if (*dst) (*dst)[0] = 0;
}

static int bind_add(int kind, void *p, int aux)
{
    int id = g_next_id++;
    if (g_nbind < 192) {
        g_binds[g_nbind].id = id;
        g_binds[g_nbind].kind = kind;
        g_binds[g_nbind].p = p;
        g_binds[g_nbind].aux = aux;
        g_nbind++;
    }
    return id;
}

static void binds_reset(void)
{
    g_nbind = 0;
    g_next_id = ID_EDIT_BASE;
}

static HWND ui_get(int id)
{
    return g_app.hpage ? GetDlgItem(g_app.hpage, id) : NULL;
}

void ui_commit(void)
{
    for (int i = 0; i < g_nbind; i++) {
        HWND h = ui_get(g_binds[i].id);
        if (!h || !IsWindow(h)) continue;

        wchar_t buf[1024];
        switch (g_binds[i].kind) {
        case BK_INT:
        case BK_BITS: {
            GetWindowTextW(h, buf, 1024);
            int v = _wtoi(buf);
            if (g_binds[i].kind == BK_BITS) v &= g_binds[i].aux;
            *(int *)g_binds[i].p = v;
            break;
        }
        case BK_FLOAT:
            GetWindowTextW(h, buf, 1024);
            *(float *)g_binds[i].p = (float)_wtof(buf);
            break;
        case BK_STR: {
            int len = GetWindowTextLengthW(h);
            if (len > 4000) len = 4000;
            wchar_t *big = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)(len + 1));
            if (big) {
                GetWindowTextW(h, big, len + 1);
                char u8[12000];
                w_to_u8(big, u8, sizeof(u8));
                replace_str((char **)g_binds[i].p, u8);
                free(big);
            }
            break;
        }
        case BK_BOOL:
            *(int *)g_binds[i].p =
                (SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED) ? 1 : 0;
            break;
        }
    }
}

/* ------------------------------------------------------------------ */
/* 布局辅助                                                           */
/* ------------------------------------------------------------------ */

static int page_w(ps_app *a)
{
    RECT r;
    GetClientRect(a->hcontent, &r);
    int w = r.right - 24;
    return w > 700 ? w : 700;
}

static void hd(ps_app *a, const char *text, int x, int y)
{
    wchar_t wt[256];
    u8_to_w(text, wt, 256);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_NOPREFIX,
           x, y, 520, 24, 0, th_f_num);
}

static void row_label(ps_app *a, const char *text, int x, int y, int w)
{
    wchar_t wt[256];
    u8_to_w(text, wt, 256);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_NOPREFIX,
           x, y + 6, w, 22, 0, th_f_body);
}

static void note(ps_app *a, const char *text, int x, int y, int w)
{
    wchar_t wt[512];
    u8_to_w(text, wt, 512);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_NOPREFIX,
           x, y, w, 20, 0, th_f_small);
}

static HWND ed_int(ps_app *a, int *p, int x, int y, int w)
{
    wchar_t buf[32];
    swprintf(buf, 32, L"%d", *p);
    int id = bind_add(BK_INT, p, 0);
    return ui_add(a->hpage, L"EDIT", buf,
                  WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER | ES_RIGHT,
                  x, y, w, 28, id, th_f_body);
}

static HWND ed_float(ps_app *a, float *p, int x, int y, int w)
{
    wchar_t buf[64];
    swprintf(buf, 64, L"%.4f", *p);
    int id = bind_add(BK_FLOAT, p, 0);
    return ui_add(a->hpage, L"EDIT", buf,
                  WS_BORDER | ES_AUTOHSCROLL | ES_RIGHT,
                  x, y, w, 28, id, th_f_body);
}

static HWND ed_str(ps_app *a, char **p, int x, int y, int w)
{
    wchar_t buf[1024];
    u8_to_w(*p ? *p : "", buf, 1024);
    int id = bind_add(BK_STR, p, 0);
    return ui_add(a->hpage, L"EDIT", buf,
                  WS_BORDER | ES_AUTOHSCROLL,
                  x, y, w, 28, id, th_f_body);
}

static HWND ed_bits(ps_app *a, int *p, int mask, int x, int y, int w)
{
    wchar_t buf[32];
    swprintf(buf, 32, L"%d", *p);
    int id = bind_add(BK_BITS, p, mask);
    return ui_add(a->hpage, L"EDIT", buf,
                  WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER | ES_RIGHT,
                  x, y, w, 28, id, th_f_body);
}

static HWND cb_bool(ps_app *a, int *p, const char *text, int x, int y, int w)
{
    wchar_t wt[256];
    u8_to_w(text, wt, 256);
    int id = bind_add(BK_BOOL, p, 0);
    HWND h = ui_add(a->hpage, L"BUTTON", wt, BS_AUTOCHECKBOX,
                    x, y, w, 24, id, th_f_body);
    SendMessageW(h, BM_SETCHECK, *p ? BST_CHECKED : BST_UNCHECKED, 0);
    return h;
}

/* ------------------------------------------------------------------ */
/* 基础信息：整页自绘                                                 */
/* ------------------------------------------------------------------ */

static void info_row(HDC dc, int x, int y, int icon, const wchar_t *label,
                     const wchar_t *value)
{
    th_icon(dc, x, y + 2, 15, icon, RGB(120, 126, 138));
    th_text(dc, x + 26, y - 3, 110, 24, label, th_f_body, C_SUB,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    th_text(dc, x + 128, y - 3, 460, 24, value, th_f_num, C_TEXT,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

static void draw_overview(HWND h, HDC dc)
{
    ps_app *a = &g_app;
    RECT rc;
    GetClientRect(h, &rc);
    int W = rc.right;

    HBRUSH bg = CreateSolidBrush(C_BG);
    FillRect(dc, &rc, bg);
    DeleteObject(bg);
    SetBkMode(dc, TRANSPARENT);

    int pad = 20;
    int cw = W - pad * 2;
    if (cw < 400) cw = 400;

    if (!a->save) {
        th_card(dc, pad, 20, cw, 320);
        th_text(dc, pad + 28, 48, cw - 56, 40, L"还没有打开存档", th_f_big, C_TEXT,
                DT_LEFT | DT_SINGLELINE);
        th_text(dc, pad + 28, 96, cw - 56, 100,
                L"点击右上角第一个按钮选择 game_record.dat，或者直接把文件拖进窗口。\r\n"
                L"所有解析与重建都在本机完成，不联网、不上传。",
                th_f_body, C_SUB, DT_LEFT | DT_WORDBREAK);

        th_hline(dc, pad + 28, 200, cw - 56, C_LINE);
        info_row(dc, pad + 28, 222, IC_INFO, L"支持格式", L"Phigros 云存档 game_record.dat");
        info_row(dc, pad + 28, 254, IC_BOX, L"内部条目", L"gameProgress / gameKey / gameRecord / settings / user");
        return;
    }

    ps_save *sv = a->save;
    float rks = ps_meta_compute_rks(&sv->rec);
    ps_stats st;
    ps_meta_stats(&sv->rec, &st);

    /* ---------- 卡片 1 ---------- */
    int y = 20;
    int c1h = 220;
    th_card(dc, pad, y, cw, c1h);

    int av = 44;
    int ax = pad + 24, ay = y + 20;
    HBRUSH ab = CreateSolidBrush(RGB(228, 233, 245));
    HGDIOBJ ob = SelectObject(dc, ab);
    HGDIOBJ op = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, ax, ay, ax + av, ay + av);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    DeleteObject(ab);

    wchar_t initial[8] = L"?";
    if (sv->user.selfIntro && sv->user.selfIntro[0]) {
        wchar_t all[256];
        u8_to_w(sv->user.selfIntro, all, 256);
        initial[0] = all[0];
        initial[1] = 0;
    }
    th_text(dc, ax, ay + 2, av, av - 2, initial, th_f_title, RGB(70, 92, 140),
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    wchar_t nick[512] = L"（未设置签名）";
    if (sv->user.selfIntro && sv->user.selfIntro[0])
        u8_to_w(sv->user.selfIntro, nick, 512);
    th_text(dc, ax + av + 16, ay - 4, cw - 200, 30, nick, th_f_title, C_TEXT,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    wchar_t sub[256];
    swprintf(sub, 256, L"progress v%d  ·  key v%d  ·  record v%d",
             sv->progress.version, sv->keys.version, sv->rec.version);
    th_text(dc, ax + av + 16, ay + 24, cw - 200, 20, sub, th_f_small, C_SUB,
            DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    wchar_t fname[MAX_PATH];
    if (a->has_path) {
        const wchar_t *p = wcsrchr(a->path, L'\\');
        wcscpy(fname, p ? p + 1 : a->path);
    } else {
        wcscpy(fname, L"game_record.dat");
    }
    th_text(dc, pad + cw - 320, y + 22, 296, 20, fname, th_f_small, C_SUB,
            DT_RIGHT | DT_SINGLELINE);
    wchar_t kb[64];
    swprintf(kb, 64, L"%.1f KB", (double)sv->original_len / 1024.0);
    th_text(dc, pad + cw - 320, y + 42, 296, 20, kb, th_f_small, C_SUB,
            DT_RIGHT | DT_SINGLELINE);

    th_hline(dc, pad + 24, y + 80, cw - 48, C_LINE);

    wchar_t buf[256];
    int ry = y + 92;

    swprintf(buf, 256, L"%s", (sv->user.avatar && sv->user.avatar[0]) ? L"已设置" : L"未设置");
    info_row(dc, pad + 24, ry, IC_USER, L"头像 ID", buf);
    ry += 30;

    swprintf(buf, 256, L"%.4f", rks);
    info_row(dc, pad + 24, ry, IC_CHART, L"RKS", buf);
    ry += 30;

    swprintf(buf, 256, L"%d 个谱面   ·   Φ %d   ·   FC %d", st.charts, st.phi, st.fc);
    info_row(dc, pad + 24, ry, IC_TROPHY, L"谱面成绩", buf);
    ry += 30;

    swprintf(buf, 256, L"%d", sv->progress.challengeModeRank);
    info_row(dc, pad + 24, ry, IC_STAR, L"课题分", buf);

    /* ---------- 卡片 2：四格 ---------- */
    y += c1h + 16;
    int c2h = 96;
    th_card(dc, pad, y, cw, c2h);

    struct { const wchar_t *label; wchar_t value[32]; } cells[4];
    swprintf(cells[0].value, 32, L"%.4f", rks);
    cells[0].label = L"RKS";
    swprintf(cells[1].value, 32, L"%d", sv->progress.money[4]);
    cells[1].label = L"Data 货币";
    swprintf(cells[2].value, 32, L"%d", st.charts);
    cells[2].label = L"谱面记录";
    swprintf(cells[3].value, 32, L"%d", sv->keys.nkeys);
    cells[3].label = L"收藏 Key";

    int cellw = (cw - 48) / 4;
    for (int i = 0; i < 4; i++) {
        int cx = pad + 24 + i * cellw;
        if (i > 0) {
            HPEN p = CreatePen(PS_SOLID, 1, C_LINE);
            HGDIOBJ o = SelectObject(dc, p);
            MoveToEx(dc, cx - 14, y + 20, NULL);
            LineTo(dc, cx - 14, y + 72);
            SelectObject(dc, o);
            DeleteObject(p);
        }
        th_text(dc, cx, y + 16, cellw - 16, 20, cells[i].label, th_f_small, C_SUB,
                DT_LEFT | DT_SINGLELINE);
        th_text(dc, cx, y + 38, cellw - 16, 40, cells[i].value, th_f_big, C_TEXT,
                DT_LEFT | DT_SINGLELINE);
    }

    /* ---------- 卡片 3：章节 ---------- */
    y += c2h + 16;
    int c3h = 200;
    th_card(dc, pad, y, cw, c3h);

    th_text(dc, pad + 24, y + 12, 300, 24, L"章节进度", th_f_num, C_TEXT,
            DT_LEFT | DT_SINGLELINE);

    struct {
        const wchar_t *name;
        int done;
        const wchar_t *note2;
    } rows[3] = {
        { L"第八章 · 凌日潮汐", sv->progress.chapter8Passed,
          sv->progress.chapter8Passed ? L"已通关" :
          sv->progress.chapter8UnlockBegin ? L"进行中" : L"未解锁" },
        { L"第九章 · 表层", sv->progress.chapter9Phase2Begin,
          sv->progress.chapter9UnlockBegin ? L"已入场" : L"未解锁" },
        { L"第九章 · 里层", sv->progress.chapter9Phase2Passed,
          sv->progress.chapter9Phase2Begin ? L"进行中" : L"未解锁" },
    };

    int ry2 = y + 46;
    for (int i = 0; i < 3; i++) {
        th_text(dc, pad + 24, ry2, 220, 22, rows[i].name, th_f_body, C_TEXT,
                DT_LEFT | DT_SINGLELINE);
        th_text(dc, pad + 24, ry2 + 20, 220, 18, rows[i].note2, th_f_small,
                rows[i].done ? C_OK : C_SUB, DT_LEFT | DT_SINGLELINE);

        int bx = pad + 260, bw = cw - 260 - 24;
        if (bw > 20) {
            th_round(dc, bx, ry2 + 12, bw, 6, 6, RGB(238, 240, 245), CLR_INVALID);
            if (rows[i].done)
                th_round(dc, bx, ry2 + 12, bw, 6, 6, RGB(120, 140, 200), CLR_INVALID);
        }
        ry2 += 46;
    }

    if (sv->nwarnings > 0) {
        wchar_t warn[256];
        swprintf(warn, 256, L"该存档有 %d 条格式告警，详情见「原始数据」页", sv->nwarnings);
        th_text(dc, pad + 24, y + c3h - 30, cw - 48, 20, warn, th_f_small, C_WARN,
                DT_LEFT | DT_SINGLELINE);
    }
}

static LRESULT CALLBACK OverviewProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        draw_overview(h, dc);
        EndPaint(h, &ps);
        return 0;
    }
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, msg, wp, lp);
}

void view_overview_build(ps_app *a)
{
    static int reg = 0;
    if (!reg) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = OverviewProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = L"PhiOverview";
        RegisterClassExW(&wc);
        reg = 1;
    }
    RECT rc;
    GetClientRect(a->hpage, &rc);

    /* 内容实际需要的高度：3 张卡片 + 边距 */
    int need = 20 + 220 + 16 + 96 + 16 + 200 + 20;
    if (rc.bottom > need) need = rc.bottom;
    if (need > a->page_h) a->page_h = need;

    HWND h = CreateWindowExW(0, L"PhiOverview", L"", WS_CHILD | WS_VISIBLE,
                             0, 0, rc.right, need, a->hpage,
                             (HMENU)(INT_PTR)9998,
                             GetModuleHandleW(NULL), NULL);
    if (h && a->nctrls < 160) a->ctrls[a->nctrls++] = h;
}

/* ------------------------------------------------------------------ */
/* 货币解锁                                                           */
/* ------------------------------------------------------------------ */

void view_money_build(ps_app *a)
{
    binds_reset();
    ps_save *s = a->save;
    if (!s) return;

    int W = page_w(a);
    int cw = W - 40;
    int x = 20, y = 20;

    ui_card(x, y, cw, 250);
    hd(a, "货币", x + 24, y + 18);

    static const char *NAMES[5] = { "货币 0（KB）", "货币 1", "货币 2", "货币 3", "Data" };
    int ry = y + 54;
    for (int i = 0; i < 5; i++) {
        row_label(a, NAMES[i], x + 24, ry, 140);
        ed_int(a, &s->progress.money[i], x + 180, ry, 130);
        ry += 36;
    }

    y += 250 + 16;
    ui_card(x, y, cw, 124);
    hd(a, "课题模式", x + 24, y + 18);
    row_label(a, "课题分（0-999）", x + 24, y + 56, 150);
    ed_int(a, &s->progress.challengeModeRank, x + 184, y + 56, 130);
    note(a, "课题分是累计值，游戏内显示为整数。", x + 24, y + 94, 520);

    y += 124 + 16;
    ui_card(x, y, cw, 214);
    hd(a, "收藏品与解锁位", x + 24, y + 18);

    struct { const char *label; int *p; int mask; } items[4] = {
        { "Spasmodic 解锁（0-15）", &s->progress.unlockFlagOfSpasmodic, 0x0F },
        { "Igallta 解锁（0-15）", &s->progress.unlockFlagOfIgallta, 0x0F },
        { "Rrhar'il 解锁（0-15）", &s->progress.unlockFlagOfRharil, 0x0F },
        { "单曲解锁位（0-255）", &s->progress.flagOfSongRecordKey, 0xFF },
    };
    ry = y + 54;
    for (int i = 0; i < 4; i++) {
        row_label(a, items[i].label, x + 24, ry, 200);
        ed_bits(a, items[i].p, items[i].mask, x + 240, ry, 110);
        ry += 38;
    }
}

/* ------------------------------------------------------------------ */
/* 游戏设置                                                           */
/* ------------------------------------------------------------------ */

void view_settings_build(ps_app *a)
{
    binds_reset();
    ps_save *s = a->save;
    if (!s) return;
    ps_settings *st = &s->settings;

    int W = page_w(a);
    int cw = W - 40;
    int x = 20, y = 20;

    ui_card(x, y, cw, 216);
    hd(a, "开关", x + 24, y + 18);
    cb_bool(a, &st->chordSupport, "和弦支持", x + 24, y + 54, 240);
    cb_bool(a, &st->fcAPIndicator, "FC / AP 指示", x + 290, y + 54, 240);
    cb_bool(a, &st->enableHitSound, "打击音效", x + 24, y + 90, 240);
    cb_bool(a, &st->lowResolutionMode, "低分辨率模式", x + 290, y + 90, 240);

    hd(a, "设备名", x + 24, y + 126);
    ed_str(a, &st->deviceName, x + 24, y + 158, 420);

    y += 216 + 16;
    ui_card(x, y, cw, 320);
    hd(a, "数值", x + 24, y + 18);

    struct { const char *name; float *p; } items[6] = {
        { "亮度", &st->bright },
        { "音乐音量", &st->musicVolume },
        { "音效音量", &st->effectVolume },
        { "打击音音量", &st->hitSoundVolume },
        { "音画偏移", &st->soundOffset },
        { "按键缩放", &st->noteScale },
    };
    int ry = y + 54;
    for (int i = 0; i < 6; i++) {
        row_label(a, items[i].name, x + 24, ry, 140);
        ed_float(a, items[i].p, x + 180, ry, 130);
        ry += 38;
    }

    note(a, "这些是游戏内设置的原值，改动后进游戏会覆盖当前值。", x + 24, ry + 8, 640);

    /* ---- 曲库（定数表）在线更新 ---- */
    y += 320 + 16;
    ui_card(x, y, cw, 184);
    hd(a, "曲库（定数表）", x + 24, y + 18);

    ps_meta_status ms;
    ps_meta_get_status(&ms);
    char line[1200];
    if (ms.from_cache) {
        if (ms.url[0])
            snprintf(line, sizeof(line), "当前：已导入 %d 首 · 来源 %s", ms.rows, ms.url);
        else
            snprintf(line, sizeof(line), "当前：已导入 %d 首", ms.rows);
    } else {
        snprintf(line, sizeof(line), "当前：内置 %d 首", ms.rows);
    }
    {
        wchar_t wl[1200];
        u8_to_w(line, wl, 1200);
        ui_add(a->hpage, L"STATIC", wl, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
               x + 24, y + 48, cw - 48, 20, 0, th_f_small);
    }

    int bw0 = 104, bw1 = 60, bw2 = 84, gap = 8;
    int editw = cw - 48 - bw0 - bw1 - bw2 - gap * 3;
    if (editw < 120) editw = 120;
    int bx = x + 24;
    ui_button(a->hpage, L"自动获取最新", bx, y + 78, bw0, 28,
              ID_BTN_META_LATEST, 1);
    bx += bw0 + gap;
    HWND hed = ui_add(a->hpage, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL,
                      bx, y + 78, editw, 28, ID_EDIT_METAURL, th_f_body);
#ifndef EM_SETCUEBANNER
#define EM_SETCUEBANNER 0x1501
#endif
    if (hed)
        SendMessageW(hed, EM_SETCUEBANNER, TRUE,
                     (LPARAM)L"可选：songs.csv / phi-plugin info.csv 地址或本地路径");
    bx += editw + gap;
    ui_button(a->hpage, L"导入", bx, y + 78, bw1, 28, ID_BTN_META_IMPORT, 1);
    bx += bw1 + gap;
    ui_button(a->hpage, L"退回内置", bx, y + 78, bw2, 28, ID_BTN_META_RESET, 0);

    note(a, "点「自动获取最新」从社区源拉最新定数表；也可填 songs.csv / info.csv 地址或本地路径手动导入。",
         x + 24, y + 118, cw - 48);

    snprintf(line, sizeof(line), "缓存：%s（与 Python 版共用）", ms.path);
    {
        wchar_t wl[1200];
        u8_to_w(line, wl, 1200);
        ui_add(a->hpage, L"STATIC", wl, SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
               x + 24, y + 144, cw - 48, 20, 0, th_f_small);
    }
}

/* ------------------------------------------------------------------ */
/* 玩家资料                                                           */
/* ------------------------------------------------------------------ */

void view_profile_build(ps_app *a)
{
    binds_reset();
    ps_save *s = a->save;
    if (!s) return;
    ps_user *u = &s->user;

    int W = page_w(a);
    int cw = W - 40;
    int x = 20, y = 20;

    ui_card(x, y, cw, 300);
    hd(a, "展示信息", x + 24, y + 18);
    cb_bool(a, &u->showPlayerId, "显示玩家 ID", x + 24, y + 54, 240);

    row_label(a, "签名", x + 24, y + 92, 90);
    ed_str(a, &u->selfIntro, x + 120, y + 92, cw - 170);

    row_label(a, "头像", x + 24, y + 136, 90);
    ed_str(a, &u->avatar, x + 120, y + 136, cw - 170);

    row_label(a, "背景", x + 24, y + 180, 90);
    ed_str(a, &u->background, x + 120, y + 180, cw - 170);

    note(a, "头像 / 背景是游戏内的资源名（例如 Geopelia），不是文件路径。",
         x + 24, y + 228, 660);

    char line[256];
    snprintf(line, sizeof(line), "存档版本：progress v%d · key v%d · user v%d",
             s->progress.version, s->keys.version, s->user.version);
    note(a, line, x + 24, y + 254, 660);
}

/* ------------------------------------------------------------------ */
/* 剧情进度                                                           */
/* ------------------------------------------------------------------ */

void view_story_build(ps_app *a)
{
    binds_reset();
    ps_save *s = a->save;
    if (!s) return;
    ps_progress *p = &s->progress;

    int W = page_w(a);
    int cw = W - 40;
    int x = 20, y = 20;

    ui_card(x, y, cw, 190);
    hd(a, "第八章 · 凌日潮汐", x + 24, y + 18);
    cb_bool(a, &p->chapter8UnlockBegin, "已入场", x + 24, y + 54, 180);
    cb_bool(a, &p->chapter8UnlockSecondPhase, "进入第二阶段", x + 230, y + 54, 200);
    cb_bool(a, &p->chapter8Passed, "已通关", x + 450, y + 54, 180);

    row_label(a, "曲目解锁位（0-63）", x + 24, y + 100, 180);
    ed_bits(a, &p->chapter8SongUnlocked, 0x3F, x + 210, y + 100, 110);
    note(a, "第八章通关是第九章的前置条件。", x + 350, y + 106, 420);

    y += 190 + 16;
    ui_card(x, y, cw, 244);
    hd(a, "第九章 · 表层", x + 24, y + 18);
    cb_bool(a, &p->chapter9UnlockBegin, "已入场", x + 24, y + 54, 180);
    cb_bool(a, &p->chapter9SecretChallengePendingLifeUnlock,
            "隐藏挑战生命待解锁", x + 230, y + 54, 260);

    row_label(a, "曲目解锁位（0-63）", x + 24, y + 94, 180);
    ed_bits(a, &p->chapter9SongUnlocked, 0x3F, x + 210, y + 94, 110);

    row_label(a, "生命档位（0-4）", x + 24, y + 134, 180);
    ed_int(a, &p->chapter9SecretChallengeLifeTier, x + 210, y + 134, 110);

    row_label(a, "当前选用档位", x + 350, y + 134, 130);
    ed_int(a, &p->chapter9SecretChallengeSelectedLifeTier, x + 490, y + 134, 110);

    row_label(a, "密码", x + 24, y + 178, 180);
    ed_str(a, &p->chapter9SecretPassword, x + 210, y + 178, 220);

    y += 244 + 16;
    ui_card(x, y, cw, 214);
    hd(a, "第九章 · 里层", x + 24, y + 18);
    cb_bool(a, &p->chapter9Phase2Begin, "已入场", x + 24, y + 54, 180);
    cb_bool(a, &p->chapter9Phase2Passed, "已通关", x + 230, y + 54, 180);
    cb_bool(a, &p->c9BaselineChallengeReached, "达成基础挑战", x + 440, y + 54, 220);

    row_label(a, "曲目解锁位（0-63）", x + 24, y + 94, 180);
    ed_bits(a, &p->chapter9Phase2SongUnlocked, 0x3F, x + 210, y + 94, 110);

    row_label(a, "剧情阶段（0-4）", x + 24, y + 134, 180);
    ed_int(a, &p->chapter9Phase2Step, x + 210, y + 134, 110);

    y += 214 + 16;
    ui_card(x, y, cw, 190);
    hd(a, "其他", x + 24, y + 18);
    cb_bool(a, &p->isFirstRun, "首次运行标记", x + 24, y + 54, 220);
    cb_bool(a, &p->legacyChapterFinished, "旧版章节已通关", x + 290, y + 54, 220);

    row_label(a, "已通关章节", x + 24, y + 94, 120);
    ed_str(a, &p->completed, x + 150, y + 94, 380);

    note(a, "completed 是逗号分隔的章节号，例如 1,2,3,4,5,6,7,8",
         x + 24, y + 134, 600);
}
