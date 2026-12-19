/* views2.c - 章节快捷操作 / 成绩记录 / 收藏 Key / 原始数据 */
#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <commctrl.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pssave.h"
#include "psmeta.h"
#include "psdiff.h"
#include "theme.h"
#include "ui.h"

/* ------------------------------------------------------------------ */
/* 章节解锁：批量操作                                                 */
/* ------------------------------------------------------------------ */

void view_chapters_build(ps_app *a)
{
    ps_save *s = a->save;
    if (!s) return;

    RECT cr;
    GetClientRect(a->hcontent, &cr);
    int W = cr.right - 24;
    int cw = W - 40;
    int x = 20, y = 20;

    static const struct { const char *name; const char *desc; int act; } ACTS[] = {
        { "第八章全通关", "入场 + 第二阶段 + 通关 + 六首曲目", 1 },
        { "第九章表层全解锁", "入场 + 全部曲目 + 最高生命档位", 2 },
        { "第九章里层全解锁", "入场 + 全部曲目 + 剧情阶段 4", 3 },
        { "解锁全部单曲", "所有 Key 的 songs 位置 1", 4 },
        { "解锁全部曲绘", "所有 Key 的 illustration 位置 1", 5 },
        { "解锁全部收藏品", "所有 Key 的 collections 位置 1", 6 },
        { "把所有 Key 的 flags 清零", "保留状态位，只清计数", 7 },
        { "回退到「第八章入场」", "清空第九与第八章后续进度", 8 },
    };

    ui_card(x, y, cw, 476);
    wchar_t wt[256];
    u8_to_w("批量操作", wt, 256);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT, x + 24, y + 16, 400, 24, 0, th_f_num);

    /* 实时显示当前已累积的改动，避免"点了没反应"的观感 */
    {
        int n = ui_diff_count();
        wchar_t info[256];
        if (n > 0)
            swprintf(info, 256, L"当前已累积 %d 项改动 —— 切到「改动预览」页可逐项核对", n);
        else
            wcscpy(info, L"当前没有任何改动");
        ui_add(a->hpage, L"STATIC", info, SS_LEFT,
               x + 24, y + 46, 700, 20, 0, th_f_small);
    }

    int ry = y + 76;
    for (int i = 0; i < 8; i++) {
        u8_to_w(ACTS[i].name, wt, 256);
        ui_button(a->hpage, wt, x + 24, ry, 220, 32,
              ID_BTN_BASE + ACTS[i].act, i < 3 ? 1 : 0);

        wchar_t wd[256];
        u8_to_w(ACTS[i].desc, wd, 256);
        ui_add(a->hpage, L"STATIC", wd, SS_LEFT,
               x + 260, ry + 6, 520, 22, 0, th_f_small);

        ry += 44;
    }

    u8_to_w("这些操作只改解锁标志位，不会伪造成绩。改完记得导出并在游戏内同步。",
            wt, 256);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT,
           x + 24, y + 448, 700, 22, 0, th_f_small);
}

static void apply_bulk(ps_app *a, int act)
{
    ps_save *s = a->save;
    if (!s) return;
    ps_progress *p = &s->progress;
    int key_changed = 0;

    switch (act) {
    case 1:
        p->chapter8UnlockBegin = 1;
        p->chapter8UnlockSecondPhase = 1;
        p->chapter8Passed = 1;
        p->chapter8SongUnlocked = 0x3F;
        break;
    case 2:
        if (!p->chapter8Passed) {
            ui_status(L"第九章依赖第八章通关，请先执行「第八章全通关」", 2);
            return;
        }
        p->chapter9UnlockBegin = 1;
        p->chapter9SongUnlocked = 0x3F;
        p->chapter9SecretChallengeLifeTier = 4;
        break;
    case 3:
        p->chapter9Phase2Begin = 1;
        p->chapter9Phase2SongUnlocked = 0x3F;
        p->chapter9Phase2Step = 4;
        p->c9BaselineChallengeReached = 1;
        break;
    case 4:
    case 5:
    case 6: {
        int bit = (act == 4) ? 1 : (act == 5) ? 3 : 2;

        /* 实测结论：这三个位只能填 1。
           1 → 曲绘 191/330（正常）
           3 → 1/330（被当无效数据，整份 keyList 被游戏丢弃）
           9 → 1/330（同上）
           所以固定写 1，并把之前误写的 3 / 9 一并归位。 */
        const uint8_t TARGET = 1;

        for (int i = 0; i < s->keys.nkeys; i++) {
            ps_key *k = &s->keys.keys[i];
            int oldtype = k->type;
            int newtype = oldtype | (1 << bit);

            if (newtype == oldtype) {
                /* 位已存在：把该位的值归一到 1（修复之前写入的 9） */
                int idx = 0;
                for (int b = 0; b < bit; b++)
                    if ((oldtype >> b) & 1) idx++;
                if (idx < k->nflags && k->flags && k->flags[idx] != TARGET) {
                    k->flags[idx] = TARGET;              /* 3 / 9 一律归位成 1 */
                    key_changed++;
                }
                continue;
            }

            /* 新置位：flags 与 type 的置位位按顺序一一对应，
               必须在正确的位序上插入，不能追加到末尾 */
            uint8_t nf[5];
            int n = 0;
            for (int b = 0; b < 5; b++) {
                if (!((newtype >> b) & 1)) continue;
                if ((oldtype >> b) & 1) {
                    int oldidx = 0;
                    for (int ob = 0; ob < b; ob++)
                        if ((oldtype >> ob) & 1) oldidx++;
                    nf[n++] = (oldidx < k->nflags && k->flags) ? k->flags[oldidx] : TARGET;
                } else {
                    nf[n++] = TARGET;
                }
            }
            uint8_t *p = (uint8_t *)realloc(k->flags, (size_t)n);
            if (!p) continue;
            memcpy(p, nf, (size_t)n);
            k->flags = p;
            k->nflags = n;
            k->type = newtype;
            key_changed++;
        }
        break;
    }

    case 7:
        for (int i = 0; i < s->keys.nkeys; i++)
            for (int j = 0; j < s->keys.keys[i].nflags; j++)
                s->keys.keys[i].flags[j] = 0;
        break;
    case 8:
        p->chapter8UnlockBegin = 1;
        p->chapter8UnlockSecondPhase = 0;
        p->chapter8Passed = 0;
        p->chapter8SongUnlocked = 0;
        p->chapter9UnlockBegin = 0;
        p->chapter9SongUnlocked = 0;
        p->chapter9Phase2Begin = 0;
        p->chapter9Phase2Passed = 0;
        p->chapter9Phase2SongUnlocked = 0;
        p->chapter9Phase2Step = 0;
        break;
    }

    if ((act == 4 || act == 5 || act == 6) && key_changed == 0) {
        wchar_t w0[256];
        swprintf(w0, 256, L"所有 %d 个 Key 的对应位已经是解锁状态，没有需要修改的",
                 s->keys.nkeys);
        ui_status(w0, 0);
        return;
    }

    ui_mark_dirty();
    ui_status(L"已应用，切换页面或导出时生效", 1);
    const char *msg = NULL;
    switch (act) {
    case 1: msg = "第八章已全部解锁"; break;
    case 2: msg = "第九章表层已解锁"; break;
    case 3: msg = "第九章里层已解锁"; break;
    case 4: msg = "已解锁全部单曲"; break;
    case 5: msg = "已解锁全部曲绘"; break;
    case 6: msg = "已解锁全部收藏品"; break;
    case 7: msg = "Key flags 已清零"; break;
    case 8: msg = "已回退到第八章入场"; break;
    }
    if (msg) {
        wchar_t w[128];
        u8_to_w(msg, w, 128);
        ui_status(w, 1);
    }
    ui_refresh();
}

/* ------------------------------------------------------------------ */
/* 成绩记录                                                           */
/* ------------------------------------------------------------------ */

typedef struct { int rec; int diff; } chart_ref;

static chart_ref *g_charts;
static int g_ncharts;
static HWND g_lv;
static HWND g_edit_score;
static HWND g_edit_acc;
static HWND g_chk_selall;       /* 筛选卡里的「全选」复选框 */
static HWND g_lbl_rechint;      /* 编辑卡里的勾选状态提示 */
static int g_sel_rec = -1;
static int g_sel_diff = -1;
static int g_sort_col = 3;
static int g_sort_desc = 1;
static ps_save *g_sort_save;

/* 勾选状态：按 (record 下标 * PS_NDIFF + 难度) 建位图，筛选/排序/重画都不丢。
   与 Python 版 state.rec.sel 一个意思，只是 key 换成存档里的固定位置。 */
static unsigned char *g_checked;
static int g_checked_cap;
static int g_checked_n;
static int g_filling;           /* 重建列表期间忽略 LVN_ITEMCHANGED 的勾选回调 */

static void rec_checked_reset(int nrecords)
{
    free(g_checked);
    g_checked = NULL;
    g_checked_cap = 0;
    g_checked_n = 0;
    int cap = nrecords * PS_NDIFF;
    if (cap <= 0) return;
    g_checked = (unsigned char *)calloc((size_t)cap, 1);
    if (g_checked) g_checked_cap = cap;
}

static int rec_is_checked(int rec, int diff)
{
    int key = rec * PS_NDIFF + diff;
    if (!g_checked || key < 0 || key >= g_checked_cap) return 0;
    return g_checked[key] != 0;
}

static void rec_set_checked(int rec, int diff, int on)
{
    int key = rec * PS_NDIFF + diff;
    if (!g_checked || key < 0 || key >= g_checked_cap) return;
    int cur = g_checked[key] != 0;
    if (cur == (on ? 1 : 0)) return;
    g_checked[key] = on ? 1 : 0;
    g_checked_n += on ? 1 : -1;
    if (g_checked_n < 0) g_checked_n = 0;
}

static void rec_checked_clear(void)
{
    if (g_checked && g_checked_cap > 0) memset(g_checked, 0, (size_t)g_checked_cap);
    g_checked_n = 0;
}

/* 同步「全选」复选框与编辑卡提示文字（勾选数变了就调一次） */
static void sync_rec_checks(void)
{
    if (g_chk_selall) {
        int total = g_ncharts;
        int on = 0;
        for (int i = 0; i < total; i++) {
            if (rec_is_checked(g_charts[i].rec, g_charts[i].diff)) on++;
        }
        SendMessageW(g_chk_selall, BM_SETCHECK,
                     (total > 0 && on == total) ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (g_lbl_rechint) {
        wchar_t buf[256];
        if (g_checked_n > 0)
            swprintf(buf, 256, L"已勾选 %d 条 · 点「应用修改」批量生效", g_checked_n);
        else
            swprintf(buf, 256, L"未勾选 · 只改选中行；填 1000000 自动置 FC");
        SetWindowTextW(g_lbl_rechint, buf);
    }
}

/* 大小写不敏感的子串匹配（曲名里常有英文，用户不会在意大小写） */
static int lower_match(const char *hay, const char *needle)
{
    if (!needle || !*needle) return 1;
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nl && p[i] &&
               tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i]))
            i++;
        if (i == nl) return 1;
    }
    return 0;
}

static float chart_sort_value(const ps_save *s, const chart_ref *c, int col)
{
    const ps_record *r = &s->rec.records[c->rec];
    const ps_level *lv = &r->lv[c->diff];
    switch (col) {
    case 0: return (float)c->rec;
    case 1: return (float)c->diff;
    case 2: { float k = ps_meta_constant(r->name, c->diff); return k < 0 ? -1.0f : k; }
    case 3: return (float)lv->score;
    case 4: return lv->acc;
    case 5: return (float)((r->fc >> c->diff) & 1);
    default: return 0;
    }
}

static int cmp_chart(const void *pa, const void *pb)
{
    const chart_ref *x = (const chart_ref *)pa;
    const chart_ref *y = (const chart_ref *)pb;
    float vx = chart_sort_value(g_sort_save, x, g_sort_col);
    float vy = chart_sort_value(g_sort_save, y, g_sort_col);
    int r = 0;
    if (vx < vy) r = -1;
    else if (vx > vy) r = 1;
    if (g_sort_desc) r = -r;
    if (r == 0) {
        if (x->rec != y->rec) return x->rec - y->rec;
        return x->diff - y->diff;
    }
    return r;
}

static void fill_records(ps_app *a, HWND lv)
{
    ps_save *s = a->save;
    if (!lv) return;
    g_filling = 1;
    ListView_DeleteAllItems(lv);
    free(g_charts);
    g_charts = NULL;
    g_ncharts = 0;
    if (!s) { g_filling = 0; return; }

    int cap = s->rec.nrecords * PS_NDIFF + 8;
    chart_ref *arr = (chart_ref *)malloc(sizeof(chart_ref) * (size_t)cap);
    if (!arr) { g_filling = 0; return; }

    char filt[128];
    strncpy(filt, a->filter, sizeof(filt) - 1);
    filt[sizeof(filt) - 1] = 0;

    int n = 0;
    for (int i = 0; i < s->rec.nrecords; i++) {
        const ps_record *r = &s->rec.records[i];
        if (a->rec_only) {
            int any = 0;
            for (int k = 0; k < PS_NDIFF; k++) if (r->lv[k].present) any = 1;
            if (!any) continue;
        }
        if (filt[0]) {
            /* 同时匹配存档里的 id 和曲库里的显示名，和 Python 版一致 */
            const ps_song *sg = ps_meta_find(r->name);
            char hay[512];
            snprintf(hay, sizeof(hay), "%s %s", r->name, sg ? sg->name : "");
            if (!lower_match(hay, filt)) continue;
        }
        for (int k = 0; k < PS_NDIFF; k++) {
            if (!r->lv[k].present) continue;
            arr[n].rec = i;
            arr[n].diff = k;
            n++;
        }
    }

    g_sort_save = s;
    if (n > 1) qsort(arr, (size_t)n, sizeof(chart_ref), cmp_chart);

    g_charts = arr;
    g_ncharts = n;

    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < n; i++) {
        const ps_record *r = &s->rec.records[arr[i].rec];
        const ps_level *lvl = &r->lv[arr[i].diff];

        wchar_t wname[512];
        u8_to_w(r->name, wname, 512);
        size_t L = wcslen(wname);
        if (L > 2 && wname[L - 2] == L'.' && wname[L - 1] == L'0') wname[L - 2] = 0;

        wchar_t wdiff[8];
        u8_to_w(PS_DIFF_NAMES[arr[i].diff], wdiff, 8);

        float k = ps_meta_constant(r->name, arr[i].diff);
        wchar_t wconst[16];
        if (k < 0) wcscpy(wconst, L"—");
        else swprintf(wconst, 16, L"%.1f", k);

        wchar_t wscore[32], wacc[32], wfc[8];
        swprintf(wscore, 32, L"%d", lvl->score);
        swprintf(wacc, 32, L"%.2f%%", (double)lvl->acc);
        wcscpy(wfc, ((r->fc >> arr[i].diff) & 1) ? L"FC" : L"—");

        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT | LVIF_PARAM;
        it.iItem = i;
        it.iSubItem = 0;
        it.pszText = wname;
        it.lParam = (LPARAM)((arr[i].rec << 8) | arr[i].diff);
        int row = (int)SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&it);
        if (row < 0) continue;

        ListView_SetItemText(lv, row, 1, wdiff);
        ListView_SetItemText(lv, row, 2, wconst);
        ListView_SetItemText(lv, row, 3, wscore);
        ListView_SetItemText(lv, row, 4, wacc);
        ListView_SetItemText(lv, row, 5, wfc);
        /* 行首复选框（LVS_EX_CHECKBOXES）：1 = 未勾，2 = 已勾 */
        ListView_SetItemState(lv, row,
            INDEXTOSTATEIMAGEMASK(rec_is_checked(arr[i].rec, arr[i].diff) ? 2 : 1),
            LVIS_STATEIMAGEMASK);
    }
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lv, NULL, TRUE);
    g_filling = 0;
    sync_rec_checks();

    wchar_t st[128];
    swprintf(st, 128, L"共 %d 条谱面成绩", n);
    ui_status(st, 0);
}

static void load_selection_into_editors(void)
{
    if (g_sel_rec < 0 || !g_app.save) return;
    const ps_record *r = &g_app.save->rec.records[g_sel_rec];
    const ps_level *lv = &r->lv[g_sel_diff];
    wchar_t buf[64];
    swprintf(buf, 64, L"%d", lv->score);
    SetWindowTextW(g_edit_score, buf);
    swprintf(buf, 64, L"%.4f", (double)lv->acc);
    SetWindowTextW(g_edit_acc, buf);
}

/* 写入一条成绩并做一致性校正：游戏会校验「分数 / ACC / FC 标记」三者自洽，
   不自洽的记录会被整条丢弃（表现就是"改了不生效"）。
   - 满分 1000000 必然是全连，必须同时置 FC 位、ACC 100
   - ACC 100 且已标 FC，则分数必然也是满分 */
static void apply_record_score(ps_record *r, int d, int score, float acc)
{
    r->lv[d].score = score;
    r->lv[d].acc = acc;
    if (r->lv[d].score >= 1000000) {
        r->lv[d].score = 1000000;
        r->lv[d].acc = 100.0f;
        r->fc |= (1 << d);
    } else if (r->lv[d].acc >= 100.0f) {
        r->lv[d].acc = 100.0f;
        if ((r->fc >> d) & 1) r->lv[d].score = 1000000;
    } else if (r->lv[d].acc >= 99.9999f) {
        r->lv[d].acc = 99.99f;
    }
}

void view_records_build(ps_app *a)
{
    ps_save *s = a->save;
    if (!s) return;

    /* 进页面时清空勾选（换了存档或重建页面都不该沿用旧的勾选） */
    rec_checked_reset(s->rec.nrecords);
    g_chk_selall = NULL;
    g_lbl_rechint = NULL;

    RECT cr;
    GetClientRect(a->hcontent, &cr);
    int W = cr.right - 24;
    int H = cr.bottom;
    int cw = W - 40;
    int x = 20, y = 20;

    /* 筛选卡 */
    ui_card(x, y, cw, 76);

    wchar_t wt[128];
    u8_to_w("曲名筛选", wt, 128);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_CENTERIMAGE,
           x + 24, y + 22, 80, 28, 0, th_f_body);

    wchar_t wfilter[128];
    u8_to_w(a->filter, wfilter, 128);
    ui_add(a->hpage, L"EDIT", wfilter, WS_BORDER | ES_AUTOHSCROLL,
           x + 108, y + 22, 240, 28, ID_EDIT_FILTER, th_f_body);

    u8_to_w("只看已游玩", wt, 128);
    HWND cb = ui_add(a->hpage, L"BUTTON", wt, BS_AUTOCHECKBOX,
                     x + 368, y + 24, 140, 24, ID_CHK_RECONLY, th_f_body);
    SendMessageW(cb, BM_SETCHECK, a->rec_only ? BST_CHECKED : BST_UNCHECKED, 0);

    /* 全选当前列表 + 清空勾选 */
    u8_to_w("全选", wt, 128);
    g_chk_selall = ui_add(a->hpage, L"BUTTON", wt, BS_AUTOCHECKBOX,
                          x + 522, y + 24, 66, 24, ID_CHK_SELALL, th_f_body);
    u8_to_w("清空勾选", wt, 128);
    ui_button(a->hpage, wt, x + 600, y + 23, 88, 26, ID_BTN_SEL_CLEAR, 0);

    /* 表格卡 */
    y += 76 + 16;
    int card_h = H - y - 108;
    if (card_h < 240) card_h = 240;
    ui_card(x, y, cw, card_h);

    HWND lv = ui_add(a->hpage, WC_LISTVIEWW, L"",
                     WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                     x + 12, y + 12, cw - 24, card_h - 24,
                     ID_LIST_RECORDS, th_f_body);
    ListView_SetExtendedListViewStyle(lv,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_CHECKBOXES);

    int listw = cw - 24;
    int fixed = 62 + 62 + 96 + 96 + 52;
    int firstcol = listw - fixed - 24;
    if (firstcol < 200) firstcol = 200;
    struct { const wchar_t *t; int w; } cols[] = {
        { L"曲目", firstcol }, { L"难度", 62 }, { L"定数", 62 },
        { L"分数", 96 }, { L"ACC", 96 }, { L"FC", 52 }
    };
    for (int i = 0; i < 6; i++) {
        LVCOLUMNW c;
        memset(&c, 0, sizeof(c));
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        c.pszText = (LPWSTR)cols[i].t;
        c.cx = cols[i].w;
        c.iSubItem = i;
        SendMessageW(lv, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&c);
    }
    g_lv = lv;
    fill_records(a, lv);

    /* 编辑卡 */
    y += card_h + 16;
    ui_card(x, y, cw, 76);

    u8_to_w("分数", wt, 128);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_CENTERIMAGE,
           x + 24, y + 22, 44, 28, 0, th_f_body);
    g_edit_score = ui_add(a->hpage, L"EDIT", L"",
                          WS_BORDER | ES_AUTOHSCROLL | ES_NUMBER | ES_RIGHT,
                          x + 72, y + 22, 110, 28, ID_EDIT_BASE + 900, th_f_body);

    u8_to_w("ACC", wt, 128);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_CENTERIMAGE,
           x + 196, y + 22, 40, 28, 0, th_f_body);
    g_edit_acc = ui_add(a->hpage, L"EDIT", L"",
                        WS_BORDER | ES_AUTOHSCROLL | ES_RIGHT,
                        x + 240, y + 22, 110, 28, ID_EDIT_BASE + 901, th_f_body);

    u8_to_w("应用修改", wt, 128);
    ui_button(a->hpage, wt, x + 362, y + 21, 100, 30, ID_BTN_APPLY, 1);

    /* 勾选状态提示（sync_rec_checks 会填内容） */
    int hintw = cw - 474 - 24;
    if (hintw < 120) hintw = 120;
    g_lbl_rechint = ui_add(a->hpage, L"STATIC", L"",
                           SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS,
                           x + 474, y + 22, hintw, 28, 0, th_f_small);

    g_sel_rec = -1;
    g_sel_diff = -1;
    SetWindowTextW(g_edit_score, L"");
    SetWindowTextW(g_edit_acc, L"");
    sync_rec_checks();
}

/* ------------------------------------------------------------------ */
/* 收藏与 Key                                                         */
/* ------------------------------------------------------------------ */

static int g_sel_key = -1;
static HWND g_lv_keys = NULL;
static HWND g_edit_keyflags = NULL;

/* 把某一行按当前数据重画（改完不用整表重建） */
static void update_key_row(int i)
{
    if (!g_lv_keys || !g_app.save) return;
    if (i < 0 || i >= g_app.save->keys.nkeys) return;

    const ps_key *k = &g_app.save->keys.keys[i];
    const wchar_t *mark[2] = { L"—", L"✓" };
    for (int b = 0; b < 5; b++)
        ListView_SetItemText(g_lv_keys, i, 1 + b, (LPWSTR)mark[(k->type >> b) & 1]);

    wchar_t wflags[256] = L"";
    for (int j = 0; j < k->nflags && j < 40; j++) {
        wchar_t tmp[8];
        swprintf(tmp, 8, L"%d ", (int)k->flags[j]);
        wcscat(wflags, tmp);
    }
    ListView_SetItemText(g_lv_keys, i, 6, wflags);
}

/* 选中行 → 把 type 位和 flags 填进编辑卡 */
static void load_key_selection(void)
{
    if (!g_app.save || g_sel_key < 0 || g_sel_key >= g_app.save->keys.nkeys) return;
    const ps_key *k = &g_app.save->keys.keys[g_sel_key];

    for (int b = 0; b < 5; b++) {
        HWND h = GetDlgItem(g_app.hpage, ID_CHK_BASE + b);
        if (h)
            SendMessageW(h, BM_SETCHECK,
                         ((k->type >> b) & 1) ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (g_edit_keyflags) {
        wchar_t w[512] = L"";
        for (int j = 0; j < k->nflags && j < 100; j++) {
            wchar_t tmp[8];
            swprintf(tmp, 8, j ? L" %d" : L"%d", (int)k->flags[j]);
            wcscat(w, tmp);
        }
        SetWindowTextW(g_edit_keyflags, w);
    }
}

/* flags 是空格/逗号分隔的 0~255 整数。解析失败返回 -1。 */
static int parse_flags(const wchar_t *s, uint8_t *out, int cap)
{
    int n = 0;
    const wchar_t *p = s;
    for (;;) {
        while (*p == L' ' || *p == L',' || *p == L'\t' || *p == L'，') p++;
        if (!*p) break;
        wchar_t *end = NULL;
        long v = wcstol(p, &end, 10);
        if (end == p) return -1;
        if (v < 0 || v > 255) return -1;
        if (n >= cap) return -1;
        out[n++] = (uint8_t)v;
        p = end;
    }
    return n;
}

static void apply_key_edit(ps_app *a)
{
    if (!a->save || g_sel_key < 0 || g_sel_key >= a->save->keys.nkeys) {
        ui_status(L"先在列表里选中一行", 2);
        return;
    }
    ps_key *k = &a->save->keys.keys[g_sel_key];

    wchar_t buf[512] = L"";
    if (g_edit_keyflags) GetWindowTextW(g_edit_keyflags, buf, 512);

    uint8_t tmp[256];
    int n = parse_flags(buf, tmp, 256);
    if (n < 0) {
        ui_status(L"flags 只能填 0~255 的整数，用空格分隔", 2);
        return;
    }

    int type = 0;
    for (int b = 0; b < 5; b++) {
        HWND h = GetDlgItem(a->hpage, ID_CHK_BASE + b);
        if (h && SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED) type |= (1 << b);
    }

    /* 存档里的硬约束：flags 的个数必须等于 type 置位数，
       否则游戏会认为这一行坏了直接丢掉。多了截断、少了补 1。 */
    int need = 0;
    for (int b = 0; b < 5; b++)
        if ((type >> b) & 1) need++;
    int adjusted = (n != need);
    if (n > need) n = need;
    while (n < need) tmp[n++] = 1;

    uint8_t *nb = NULL;
    if (n > 0) {
        nb = (uint8_t *)malloc((size_t)n);
        if (!nb) {
            ui_status(L"内存不足", 2);
            return;
        }
        memcpy(nb, tmp, (size_t)n);
    }
    free(k->flags);
    k->flags = nb;
    k->nflags = n;
    k->type = type;

    ui_mark_dirty();
    update_key_row(g_sel_key);
    load_key_selection();
    if (adjusted)
        ui_status(L"Key 已修改 · flags 个数已按置位数自动补齐或截断", 1);
    else
        ui_status(L"Key 已修改", 1);
}

void view_keys_build(ps_app *a)
{
    ps_save *s = a->save;
    if (!s) return;

    RECT cr;
    GetClientRect(a->hcontent, &cr);
    int W = cr.right - 24;
    int H = cr.bottom;
    int cw = W - 40;
    int x = 20, y = 20;

    /* 底下要放编辑卡（76）和提示行，列表卡先让出位置 */
    int card_h = H - 20 - 44 - 92;
    if (card_h < 240) card_h = 240;

    ui_card(x, y, cw, card_h);

    HWND lv = ui_add(a->hpage, WC_LISTVIEWW, L"",
                     WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                     x + 12, y + 12, cw - 24, card_h - 24,
                     ID_LIST_KEYS, th_f_body);
    ListView_SetExtendedListViewStyle(lv,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    int listw2 = cw - 24;
    int fixed2 = 60 * 5 + 160;
    int firstcol2 = listw2 - fixed2 - 24;
    if (firstcol2 < 240) firstcol2 = 240;
    struct { const wchar_t *t; int w; } cols[] = {
        { L"曲目 ID", firstcol2 }, { L"已读", 60 }, { L"单曲", 60 },
        { L"收藏", 60 }, { L"曲绘", 60 }, { L"头像", 60 }, { L"flags", 160 }
    };
    for (int i = 0; i < 7; i++) {
        LVCOLUMNW c;
        memset(&c, 0, sizeof(c));
        c.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        c.pszText = (LPWSTR)cols[i].t;
        c.cx = cols[i].w;
        c.iSubItem = i;
        SendMessageW(lv, LVM_INSERTCOLUMNW, (WPARAM)i, (LPARAM)&c);
    }

    const wchar_t *mark[2] = { L"—", L"✓" };
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < s->keys.nkeys; i++) {
        ps_key *k = &s->keys.keys[i];
        wchar_t wname[512];
        u8_to_w(k->name, wname, 512);

        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.iSubItem = 0;
        it.pszText = wname;
        int row = (int)SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&it);
        if (row < 0) continue;

        for (int b = 0; b < 5; b++)
            ListView_SetItemText(lv, row, 1 + b, (LPWSTR)mark[(k->type >> b) & 1]);

        wchar_t wflags[256] = L"";
        for (int j = 0; j < k->nflags && j < 40; j++) {
            wchar_t tmp[8];
            swprintf(tmp, 8, L"%d ", (int)k->flags[j]);
            wcscat(wflags, tmp);
        }
        ListView_SetItemText(lv, row, 6, wflags);
    }
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    g_lv_keys = lv;

    /* 编辑卡 */
    y += card_h + 16;
    ui_card(x, y, cw, 76);

    wchar_t wt[256];
    u8_to_w("选中行", wt, 256);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_CENTERIMAGE,
           x + 24, y + 22, 60, 28, 0, th_f_body);

    static const char *type_labels[5] = { "已读", "单曲", "收藏", "曲绘", "头像" };
    for (int b = 0; b < 5; b++) {
        u8_to_w(type_labels[b], wt, 256);
        ui_add(a->hpage, L"BUTTON", wt, BS_AUTOCHECKBOX,
               x + 92 + b * 68, y + 24, 64, 24, ID_CHK_BASE + b, th_f_body);
    }

    u8_to_w("flags", wt, 256);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT | SS_CENTERIMAGE,
           x + 440, y + 22, 44, 28, 0, th_f_body);
    g_edit_keyflags = ui_add(a->hpage, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL,
                             x + 486, y + 22, 150, 28, ID_EDIT_KEYFLAGS, th_f_body);

    u8_to_w("应用修改", wt, 256);
    ui_button(a->hpage, wt, x + 652, y + 21, 100, 30, ID_BTN_APPLY, 1);

    g_sel_key = -1;
    SetWindowTextW(g_edit_keyflags, L"");
    for (int b = 0; b < 5; b++) {
        HWND h = GetDlgItem(a->hpage, ID_CHK_BASE + b);
        if (h) SendMessageW(h, BM_SETCHECK, BST_UNCHECKED, 0);
    }

    wchar_t st[128];
    swprintf(st, 128, L"共 %d 个 Key  ·  批量修改请用「章节解锁」页", s->keys.nkeys);
    ui_status(st, 0);

    y += 76 + 6;
    u8_to_w("flags 是游戏内「已读 / 已解锁」计数，个数必须与勾选的类型数一致。",
            wt, 256);
    ui_add(a->hpage, L"STATIC", wt, SS_LEFT,
           x + 4, y, cw - 8, 20, 0, th_f_small);
}

/* ------------------------------------------------------------------ */
/* 原始数据                                                           */
/* ------------------------------------------------------------------ */

void view_raw_build(ps_app *a)
{
    ps_save *s = a->save;
    if (!s) return;

    RECT cr;
    GetClientRect(a->hcontent, &cr);
    int W = cr.right - 24;
    int H = cr.bottom;
    int cw = W - 40;
    int x = 20, y = 20;

    static char buf[16384];
    int off = 0;
    off += snprintf(buf + off, sizeof(buf) - (size_t)off,
                    "文件        %s\r\n原始大小    %zu 字节\r\n\r\n",
                    s->filename ? s->filename : "game_record.dat", s->original_len);

    for (int i = 0; i < PS_NENTRY; i++) {
        const char *nm = PS_ENTRY_ORDER[i];
        int ver = 0, extra = 0;
        switch (i) {
        case PS_E_GAMEPROGRESS: ver = s->progress.version; extra = s->progress.extra_len; break;
        case PS_E_GAMEKEY:      ver = s->keys.version;     extra = s->keys.extra_len; break;
        case PS_E_SETTINGS:     ver = s->settings.version; extra = s->settings.extra_len; break;
        case PS_E_USER:         ver = s->user.version;     extra = s->user.extra_len; break;
        case PS_E_GAMERECORD:   ver = s->rec.version;      extra = s->rec.extra_len; break;
        }
        off += snprintf(buf + off, sizeof(buf) - (size_t)off,
                        "%-14s v%-3d  未知尾部 %d 字节  %s\r\n",
                        nm, ver, extra,
                        s->raw_failed[i] ? "[解析失败，原样保留]" : "OK");
    }

    off += snprintf(buf + off, sizeof(buf) - (size_t)off,
                    "\r\n曲目记录    %d 首\r\nKey         %d 个\r\n额外文件    %d 个\r\n",
                    s->rec.nrecords, s->keys.nkeys, s->nextra);

    off += snprintf(buf + off, sizeof(buf) - (size_t)off, "\r\n告警：\r\n");
    if (s->nwarnings == 0) {
        off += snprintf(buf + off, sizeof(buf) - (size_t)off, "  （无）\r\n");
    } else {
        for (int i = 0; i < s->nwarnings && off < (int)sizeof(buf) - 300; i++)
            off += snprintf(buf + off, sizeof(buf) - (size_t)off, "  ! %s\r\n", s->warnings[i]);
    }

    wchar_t *wb = (wchar_t *)malloc(sizeof(wchar_t) * 20000);
    if (!wb) return;
    u8_to_w(buf, wb, 20000);

    int eh = H - 20 - 40;
    if (eh < 240) eh = 240;
    ui_card(x, y, cw, eh);
    ui_add(a->hpage, L"EDIT", wb,
           WS_BORDER | WS_VSCROLL | WS_HSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
           x + 12, y + 12, cw - 24, eh - 24, ID_EDIT_BASE + 800, th_f_body);
    free(wb);
}

/* ------------------------------------------------------------------ */
/* 事件                                                               */
/* ------------------------------------------------------------------ */

void view_on_command(ps_app *a, int id, int code, HWND ctrl)
{
    (void)ctrl;

    if (id > ID_BTN_BASE && id < ID_BTN_BASE + 100) {
        apply_bulk(a, id - ID_BTN_BASE);
        return;
    }

    if (id == ID_BTN_APPLY + 20) {
        ui_export_show(a->hwnd);
        return;
    }
    if (id == ID_BTN_APPLY + 21) {
        ui_upload_show(a->hwnd);
        return;
    }

    /* 设置页底部的曲库（定数表）自动获取 / 导入 / 退回 */
    if (id == ID_BTN_META_LATEST && code == BN_CLICKED) {
        ui_commit();
        ui_status(L"正在从社区源获取最新曲库…", 0);
        if (a->hstatus) UpdateWindow(a->hstatus);
        char err[1200] = "";
        int n = ps_meta_install_latest(err, sizeof(err));
        if (n < 0) {
            wchar_t we[1300];
            u8_to_w(err[0] ? err : "自动获取曲库失败", we, 1300);
            ui_status(we, 2);
            return;
        }
        wchar_t msg[160];
        swprintf(msg, 160, L"已获取最新曲库：%d 首，曲名与 RKS 已按新表重算", n);
        ui_refresh_keep_scroll();
        ui_status(msg, 1);
        return;
    }
    if (id == ID_BTN_META_IMPORT && code == BN_CLICKED) {
        HWND h = a->hpage ? GetDlgItem(a->hpage, ID_EDIT_METAURL) : NULL;
        wchar_t wurl[1024] = L"";
        if (h) GetWindowTextW(h, wurl, 1024);
        char url[2048];
        w_to_u8(wurl, url, sizeof(url));
        if (!url[0]) { ui_status(L"先填曲库地址或本地文件路径，或直接点「自动获取最新」", 2); return; }

        ui_commit();
        ui_status(L"正在导入曲库…", 0);
        if (a->hstatus) UpdateWindow(a->hstatus);
        char err[512] = "";
        int n = ps_meta_install(url, err, sizeof(err));
        if (n < 0) {
            wchar_t we[600];
            u8_to_w(err[0] ? err : "导入失败", we, 600);
            ui_status(we, 2);
            return;
        }
        wchar_t msg[160];
        swprintf(msg, 160, L"已导入 %d 首曲目，曲名与 RKS 已按新表重算", n);
        ui_refresh_keep_scroll();
        ui_status(msg, 1);
        return;
    }
    if (id == ID_BTN_META_RESET && code == BN_CLICKED) {
        ui_commit();
        char err[256] = "";
        int rc = ps_meta_reset(err, sizeof(err));
        if (rc < 0) {
            wchar_t we[300];
            u8_to_w(err[0] ? err : "退回内置曲库失败", we, 300);
            ui_status(we, 2);
            return;
        }
        ui_refresh_keep_scroll();
        ui_status(rc ? L"已退回内置曲库" : L"本来就在用内置曲库", 1);
        return;
    }

    if (id == ID_BTN_APPLY) {
        if (a->view == PS_VIEW_KEYS) {
            apply_key_edit(a);
            return;
        }
        if (a->view == PS_VIEW_RECORDS) {
            wchar_t buf[64];
            GetWindowTextW(g_edit_score, buf, 64);
            int score = _wtoi(buf);
            GetWindowTextW(g_edit_acc, buf, 64);
            float acc = (float)_wtof(buf);

            if (score < 0 || score > 1000000) {
                ui_status(L"分数必须在 0 ~ 1000000 之间", 2);
                return;
            }
            if (acc < 0 || acc > 100.0001f) {
                ui_status(L"ACC 必须在 0 ~ 100 之间", 2);
                return;
            }

            /* 目标：勾选了行就批量改所有勾选项；一条都没勾时只改列表里选中的那一行 */
            ps_recdata *rd = &a->save->rec;
            int targets = 0, phi_cnt = 0;

            if (g_checked_n > 0) {
                for (int i = 0; i < rd->nrecords; i++) {
                    for (int d = 0; d < PS_NDIFF; d++) {
                        if (!rd->records[i].lv[d].present) continue;
                        if (!rec_is_checked(i, d)) continue;
                        apply_record_score(&rd->records[i], d, score, acc);
                        targets++;
                        if (rd->records[i].lv[d].score == 1000000) phi_cnt++;
                    }
                }
            } else {
                if (g_sel_rec < 0 || g_sel_rec >= rd->nrecords ||
                    g_sel_diff < 0 || g_sel_diff >= PS_NDIFF) {
                    ui_status(L"先勾选要批量修改的曲目，或在列表里选中一行", 2);
                    return;
                }
                apply_record_score(&rd->records[g_sel_rec], g_sel_diff, score, acc);
                targets = 1;
                if (rd->records[g_sel_rec].lv[g_sel_diff].score == 1000000) phi_cnt = 1;
            }

            ui_mark_dirty();
            fill_records(a, g_lv);

            wchar_t msg[128];
            if (targets > 1) {
                if (phi_cnt == targets)
                    swprintf(msg, 128, L"已批量修改 %d 条成绩 · 满分项已自动置 FC 与 ACC 100", targets);
                else
                    swprintf(msg, 128, L"已批量修改 %d 条成绩", targets);
                ui_status(msg, 1);
            } else if (phi_cnt) {
                ui_status(L"成绩已修改 · 满分已自动标记 FC 并置 ACC 100", 1);
            } else {
                ui_status(L"成绩已修改", 1);
            }
        }
        return;
    }

    if (id == ID_EDIT_FILTER && code == EN_CHANGE) {
        HWND h = a->hpage ? GetDlgItem(a->hpage, ID_EDIT_FILTER) : NULL;
        if (h) {
            wchar_t wf[128];
            GetWindowTextW(h, wf, 128);
            w_to_u8(wf, a->filter, 128);
            fill_records(a, g_lv);
        }
        return;
    }

    if (id == ID_CHK_RECONLY && code == BN_CLICKED) {
        HWND h = a->hpage ? GetDlgItem(a->hpage, ID_CHK_RECONLY) : NULL;
        if (h) {
            a->rec_only = (SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED);
            fill_records(a, g_lv);
        }
        return;
    }

    /* 全选 / 取消全选当前列表（只作用于筛选后可见的行） */
    if (id == ID_CHK_SELALL && code == BN_CLICKED) {
        HWND h = a->hpage ? GetDlgItem(a->hpage, ID_CHK_SELALL) : NULL;
        int on = h && (SendMessageW(h, BM_GETCHECK, 0, 0) == BST_CHECKED);
        g_filling = 1;
        for (int i = 0; i < g_ncharts; i++) {
            rec_set_checked(g_charts[i].rec, g_charts[i].diff, on);
            if (g_lv)
                ListView_SetItemState(g_lv, i,
                    INDEXTOSTATEIMAGEMASK(on ? 2 : 1), LVIS_STATEIMAGEMASK);
        }
        g_filling = 0;
        sync_rec_checks();
        return;
    }

    if (id == ID_BTN_SEL_CLEAR && code == BN_CLICKED) {
        rec_checked_clear();
        g_filling = 1;
        for (int i = 0; i < g_ncharts; i++) {
            if (g_lv)
                ListView_SetItemState(g_lv, i, INDEXTOSTATEIMAGEMASK(1),
                                      LVIS_STATEIMAGEMASK);
        }
        g_filling = 0;
        sync_rec_checks();
        return;
    }

    if (code == EN_KILLFOCUS || code == BN_CLICKED)
        ui_mark_dirty();
}

void view_on_notify(ps_app *a, NMHDR *hdr)
{
    if (hdr->idFrom == ID_LIST_KEYS && hdr->code == LVN_ITEMCHANGED) {
        NMLISTVIEW *nm = (NMLISTVIEW *)hdr;
        if (nm->uNewState & LVIS_SELECTED) {
            g_sel_key = nm->iItem;
            load_key_selection();
        }
        return;
    }

    if (hdr->idFrom == ID_LIST_RECORDS && hdr->code == LVN_ITEMCHANGED) {
        NMLISTVIEW *nm = (NMLISTVIEW *)hdr;
        /* 行首复选框的勾选变化：LVIS_STATEIMAGEMASK 里 1=未勾 2=已勾 */
        if (!g_filling && (nm->uChanged & LVIF_STATE) && nm->lParam) {
            UINT oldimg = (nm->uOldState & LVIS_STATEIMAGEMASK) >> 12;
            UINT newimg = (nm->uNewState & LVIS_STATEIMAGEMASK) >> 12;
            if (oldimg != newimg && (oldimg || newimg)) {
                int rec = (int)(nm->lParam >> 8);
                int diff = (int)(nm->lParam & 0xFF);
                rec_set_checked(rec, diff, newimg == 2);
                sync_rec_checks();
            }
        }
        if (nm->uNewState & LVIS_SELECTED) {
            g_sel_rec = (int)(nm->lParam >> 8);
            g_sel_diff = (int)(nm->lParam & 0xFF);
            if (g_sel_rec >= 0 && g_sel_rec < a->save->rec.nrecords)
                load_selection_into_editors();
        }
        return;
    }

    if (hdr->idFrom == ID_LIST_RECORDS && hdr->code == LVN_COLUMNCLICK) {
        NMLISTVIEW *nm = (NMLISTVIEW *)hdr;
        if (nm->iSubItem == g_sort_col) g_sort_desc = !g_sort_desc;
        else { g_sort_col = nm->iSubItem; g_sort_desc = 1; }
        if (g_sort_col == 0) g_sort_desc = 0;
        fill_records(a, g_lv);
        return;
    }
}


/* ------------------------------------------------------------------ */
/* 改动预览                                                           */
/* ------------------------------------------------------------------ */

int ui_diff_count(void)
{
    ps_save *s = g_app.save;
    if (!s || !s->original || s->original_len == 0) return 0;

    ps_save *base = ps_save_open(s->original, s->original_len, "base");
    if (!base) return 0;

    ps_diff d;
    ps_diff_init(&d);
    ps_save_diff(base, s, &d);
    int n = d.count;
    ps_diff_free(&d);
    ps_save_free(base);
    return n;
}

void view_diff_build(ps_app *a)
{
    ps_save *s = a->save;
    if (!s) return;

    RECT cr;
    GetClientRect(a->hcontent, &cr);
    int W = cr.right - 24;
    int H = cr.bottom;
    int cw = W - 40;
    int x = 20, y = 20;

    ps_save *base = ps_save_open(s->original, s->original_len, "base");
    ps_diff d;
    ps_diff_init(&d);
    if (base) {
        ps_save_diff(base, s, &d);
        ps_save_free(base);
    }

    /* 顶部摘要卡 */
    ui_card(x, y, cw, 112);

    wchar_t wt[512];
    if (d.count > 0)
        swprintf(wt, 512, L"共 %d 项改动待写入", d.count);
    else
        wcscpy(wt, L"与原始文件一致，没有任何改动");

    ui_add(a->hpage, L"STATIC", wt, SS_LEFT, x + 24, y + 14, 600, 30, 0, th_f_num);

    wchar_t sub[512];
    if (d.count > 0)
        wcscpy(sub, L"下面是逐项对比。导出或上传后，这些改动才会真正写进存档。");
    else
        wcscpy(sub, L"改点东西再回来看看 —— 比如「章节解锁」页的批量操作。");
    ui_add(a->hpage, L"STATIC", sub, SS_LEFT, x + 24, y + 48, 640, 24, 0, th_f_small);

    /* 直接在预览页操作，避免"改完不知道下一步干什么" */
    {
        int can_upload = (g_cloud_session[0] != 0);
        wchar_t wb1[64], wb2[64];
        u8_to_w("上传到云端", wb1, 64);
        u8_to_w("导出到文件", wb2, 64);

        ui_button(a->hpage, wb2, x + cw - 24 - 116 - 8 - 116, y + 66, 116, 34,
                  ID_BTN_APPLY + 20, 0);
        if (can_upload)
            ui_button(a->hpage, wb1, x + cw - 24 - 116, y + 66, 116, 34,
                      ID_BTN_APPLY + 21, 1);
        else {
            ui_button(a->hpage, wb1, x + cw - 24 - 116, y + 66, 116, 34,
                      ID_BTN_APPLY + 21, 3);
        }
        /* 覆盖掉按钮自带的文字，用自定义提示 */
        SetWindowTextW(GetDlgItem(a->hpage, ID_BTN_APPLY + 20), wb2);
        SetWindowTextW(GetDlgItem(a->hpage, ID_BTN_APPLY + 21), wb1);
    }

    /* 列表卡 */
    y += 112 + 16;
    int card_h = H - y - 20;
    if (card_h < 240) card_h = 240;
    ui_card(x, y, cw, card_h);

    HWND lv = ui_add(a->hpage, WC_LISTVIEWW, L"",
                     WS_BORDER | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                     x + 12, y + 12, cw - 24, card_h - 24,
                     ID_LIST_RECORDS + 2, th_f_body);
    ListView_SetExtendedListViewStyle(lv,
        LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    LVCOLUMNW c0;
    memset(&c0, 0, sizeof(c0));
    c0.mask = LVCF_TEXT | LVCF_WIDTH;
    c0.pszText = (LPWSTR)L"改动内容";
    c0.cx = cw - 40;
    SendMessageW(lv, LVM_INSERTCOLUMNW, 0, (LPARAM)&c0);

    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    for (int i = 0; i < d.count; i++) {
        wchar_t wl[600];
        u8_to_w(d.lines[i], wl, 600);

        LVITEMW it;
        memset(&it, 0, sizeof(it));
        it.mask = LVIF_TEXT;
        it.iItem = i;
        it.iSubItem = 0;
        it.pszText = wl;
        SendMessageW(lv, LVM_INSERTITEMW, 0, (LPARAM)&it);
    }
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);

    ps_diff_free(&d);

    if (a->dirty)
        ui_status(L"有未保存的改动 · 切到本页可随时核对", 1);
    else
        ui_status(L"与原始文件一致", 0);
}
