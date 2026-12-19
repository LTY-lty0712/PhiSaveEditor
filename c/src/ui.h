/* ui.h - Fluent 风格界面层 */
#ifndef UI_H
#define UI_H

#include <windows.h>
#include <commctrl.h>
#include "pssave.h"
#include "theme.h"

#define PS_TOP_H     56
#define PS_TAB_H     50
#define PS_STATUS_H  28
#define PS_BODY_Y    (PS_TOP_H + PS_TAB_H)

enum {
    PS_VIEW_OVERVIEW = 0,
    PS_VIEW_STORY,
    PS_VIEW_CHAPTERS,
    PS_VIEW_RECORDS,
    PS_VIEW_MONEY,
    PS_VIEW_KEYS,
    PS_VIEW_SETTINGS,
    PS_VIEW_PROFILE,
    PS_VIEW_RAW,
    PS_VIEW_DIFF,
    PS_VIEW_COUNT
};

typedef struct {
    int x, y, w, h;
} ps_card;

typedef struct {
    ps_save *save;
    int view;
    int dirty;

    wchar_t path[MAX_PATH];
    int has_path;

    HWND hwnd;
    HWND hcontent;
    HWND hpage;
    HWND hstatus;

    int page_h;
    int scroll_y;

    HWND ctrls[160];
    int nctrls;

    char filter[128];
    int sort_col;
    int sort_desc;
    int rec_only;

    int hover_btn;
    int hover_tab;
    int cloud_ready;      /* 已登录且拿到云端记录 */

    wchar_t status_text[512];
    int status_kind;
} ps_app;

extern ps_app g_app;

/* 卡片注册：视图构建时调用，页面统一绘制 */
extern ps_card g_cards[32];
extern int g_ncards;
void ui_card(int x, int y, int w, int h);

void ui_init(void);
void ui_set_save(ps_save *s);
void ui_switch_view(int view);
void ui_refresh(void);
void ui_refresh_keep_scroll(void);
void ui_status(const wchar_t *text, int kind);
void ui_mark_dirty(void);
void ui_commit(void);

void view_overview_build(ps_app *a);
void view_story_build(ps_app *a);
void view_chapters_build(ps_app *a);
void view_records_build(ps_app *a);
void view_money_build(ps_app *a);
void view_keys_build(ps_app *a);
void view_settings_build(ps_app *a);
void view_profile_build(ps_app *a);
void view_raw_build(ps_app *a);
void view_diff_build(ps_app *a);
int  ui_diff_count(void);

void u8_to_w(const char *s, wchar_t *out, int n);
void w_to_u8(const wchar_t *s, char *out, int n);
HWND ui_add(HWND parent, const wchar_t *cls, const wchar_t *text, DWORD style,
            int x, int y, int w, int h, int id, HFONT font);
void ui_clear_ctrls(ps_app *a);

HWND ui_button(HWND parent, const wchar_t *text, int x, int y, int w, int h,
               int id, int kind);
void ui_draw_button(DRAWITEMSTRUCT *dis);
void ui_login_show(HWND owner);

#include "pstaptap.h"

extern char g_cloud_session[256];
extern char g_cloud_nick[128];
extern int g_cloud_intl;
extern ps_cloud_meta g_cloud_meta;

void ui_upload_show(HWND owner);
void ui_export_show(HWND owner);

void view_on_command(ps_app *a, int id, int code, HWND ctrl);
void view_on_notify(ps_app *a, NMHDR *hdr);

enum {
    ID_BTN_APPLY = 2000,
    ID_LIST_RECORDS = 2100,
    ID_EDIT_FILTER = 2101,
    ID_CHK_RECONLY = 2102,
    ID_LIST_KEYS = 2103,
    ID_EDIT_KEYFLAGS = 2104,
    ID_EDIT_METAURL = 2105,
    ID_BTN_META_IMPORT = 2106,
    ID_BTN_META_RESET = 2107,
    ID_CHK_SELALL = 2108,
    ID_BTN_SEL_CLEAR = 2109,
    ID_BTN_META_LATEST = 2110,
    ID_EDIT_BASE = 3000,
    ID_CHK_BASE = 4000,
    ID_BTN_BASE = 5000
};

#endif
