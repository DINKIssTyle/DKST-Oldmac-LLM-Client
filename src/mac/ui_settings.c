/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "mac/ui_settings.h"
#include "core/korean_codec.h"
#include "core/json_lite.h"
#include "net/http_client.h"

#include <Dialogs.h>
#include <Controls.h>
#include <ControlDefinitions.h>
#include <Menus.h>
#include <Quickdraw.h>
#include <Scrap.h>
#include <TextEdit.h>
#include <TextUtils.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

enum {
    kSetOK = 1,
    kSetCancel = 2,
    kSetEndpointPopup = 4,
    kSetHostPort = 6,
    kSetApiKey = 8,
    kSetModelPopup = 10,
    kSetFetchBtn = 11,
    kSetSystemPrompt = 13,
    kSetTemperature = 15,
    kSetMaxHistory = 17,
    kSetNoHistoryChk = 18,
    kSetFollowServerChk = 19,
    kSetFontPopup = 21,
    kSetFontSizePopup = 23,
    kSetStreamingChk = 24
};

static const int k_font_sizes[5] = { 9, 10, 12, 14, 18 };

static char   g_model_list[LLM_MAX_MODELS][LLM_MAX_MODEL_ID_LEN];
static size_t g_model_count = 0;
static char   g_apikey_real[LLM_MAX_APIKEY_LEN];

static void dlg_set_text(DialogPtr dlg, short item, const char *cstr);

static void mask_str_for_len(size_t len, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return;
    if (len >= out_cap) len = out_cap - 1;
    memset(out, '*', len);
    out[len] = '\0';
}

static void apikey_splice(size_t sel_start, size_t sel_end,
                          const char *ins, size_t ins_len) {
    size_t cur_len = strlen(g_apikey_real);
    if (sel_start > cur_len) sel_start = cur_len;
    if (sel_end > cur_len) sel_end = cur_len;
    if (sel_end < sel_start) sel_end = sel_start;

    size_t tail_len = cur_len - sel_end;
    if (sel_start + ins_len + tail_len >= LLM_MAX_APIKEY_LEN) {
        if (sel_start + tail_len >= LLM_MAX_APIKEY_LEN - 1) {
            ins_len = 0;
        } else {
            ins_len = (LLM_MAX_APIKEY_LEN - 1) - sel_start - tail_len;
        }
    }

    memmove(g_apikey_real + sel_start + ins_len,
            g_apikey_real + sel_end,
            tail_len + 1);
    if (ins_len > 0 && ins) {
        memcpy(g_apikey_real + sel_start, ins, ins_len);
    }
}

static pascal Boolean settings_dialog_filter(DialogPtr dlg, EventRecord *ev, short *item_hit) {
    if (ev->what == keyDown || ev->what == autoKey) {
        char ch = (char)(ev->message & charCodeMask);
        if (ch == '\r' || ch == 0x03) {
            *item_hit = kSetOK;
            return true;
        }
        if (ch == 0x1B || ((ev->modifiers & cmdKey) != 0 && ch == '.')) {
            *item_hit = kSetCancel;
            return true;
        }

        /* Cmd+A: Select All in current dialog EditText */
        DialogPeek dp = (DialogPeek)dlg;
        if ((ev->modifiers & cmdKey) != 0 && (ch == 'a' || ch == 'A') && dp && dp->editField >= 0) {
            SelectDialogItemText(dlg, (short)(dp->editField + 1), 0, 32767);
            return true;
        }

        /* Mask API Key field input & Cmd+V paste */
        if (dp && (dp->editField + 1) == kSetApiKey && dp->textH) {
            TEHandle te = dp->textH;
            size_t sel_s = (size_t)(*te)->selStart;
            size_t sel_e = (size_t)(*te)->selEnd;

            if ((ev->modifiers & cmdKey) != 0) {
                if (ch == 'v' || ch == 'V') {
                    Handle h = NewHandle(0);
                    long offset = 0;
                    long sz = h ? GetScrap(h, 'TEXT', &offset) : 0;
                    if (sz > 0) {
                        HLock(h);
                        /* Strip CR/LF from pasted key */
                        char clean[LLM_MAX_APIKEY_LEN];
                        size_t w = 0;
                        for (long i = 0; i < sz && w < sizeof(clean) - 1; i++) {
                            unsigned char c = (unsigned char)(*h)[i];
                            if (c >= 0x20u && c <= 0x7Eu) clean[w++] = (char)c;
                        }
                        clean[w] = '\0';
                        HUnlock(h);
                        apikey_splice(sel_s, sel_e, clean, w);

                        char stars[LLM_MAX_APIKEY_LEN];
                        mask_str_for_len(strlen(g_apikey_real), stars, sizeof(stars));
                        dlg_set_text(dlg, kSetApiKey, stars);
                        SelectDialogItemText(dlg, kSetApiKey,
                                             (short)(sel_s + w), (short)(sel_s + w));
                    }
                    if (h) DisposeHandle(h);
                    return true;
                }
                if (ch == 'c' || ch == 'C') {
                    return true; /* Block copying masked secret */
                }
                if (ch == 'x' || ch == 'X') {
                    if (sel_e > sel_s) {
                        apikey_splice(sel_s, sel_e, NULL, 0);
                        char stars[LLM_MAX_APIKEY_LEN];
                        mask_str_for_len(strlen(g_apikey_real), stars, sizeof(stars));
                        dlg_set_text(dlg, kSetApiKey, stars);
                        SelectDialogItemText(dlg, kSetApiKey, (short)sel_s, (short)sel_s);
                    }
                    return true;
                }
                return false;
            }

            if (ch == 0x08) { /* Backspace */
                if (sel_e > sel_s) {
                    apikey_splice(sel_s, sel_e, NULL, 0);
                } else if (sel_s > 0) {
                    apikey_splice(sel_s - 1, sel_s, NULL, 0);
                }
                return false; /* Let Dialog Manager delete the '*' visually */
            } else if ((unsigned char)ch >= 0x20u && (unsigned char)ch <= 0x7Eu) {
                apikey_splice(sel_s, sel_e, &ch, 1);
                ev->message = (ev->message & ~charCodeMask) | '*';
                return false; /* Dialog Manager inserts '*' visually */
            }
        }
    }
    return false;
}

static void cstr_to_pstr(const char *src, Str255 dst) {
    size_t n = strlen(src);
    if (n > 255) n = 255;
    dst[0] = (unsigned char)n;
    if (n > 0) {
        memcpy(dst + 1, src, n);
    }
}

static void pstr_to_cstr(ConstStr255Param src, char *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0) return;
    size_t n = src[0];
    if (n >= dst_cap) n = dst_cap - 1;
    if (n > 0) {
        memcpy(dst, src + 1, n);
    }
    dst[n] = '\0';
}

static void dlg_set_text(DialogPtr dlg, short item, const char *cstr) {
    short type;
    Handle h;
    Rect r;
    Str255 pstr;
    GetDialogItem(dlg, item, &type, &h, &r);
    cstr_to_pstr(cstr, pstr);
    SetDialogItemText(h, pstr);
}

static void dlg_get_text(DialogPtr dlg, short item, char *out, size_t out_cap) {
    short type;
    Handle h;
    Rect r;
    Str255 pstr;
    GetDialogItem(dlg, item, &type, &h, &r);
    GetDialogItemText(h, pstr);
    pstr_to_cstr(pstr, out, out_cap);
}

static ControlHandle dlg_get_ctrl(DialogPtr dlg, short item) {
    short type;
    Handle h;
    Rect r;
    GetDialogItem(dlg, item, &type, &h, &r);
    return (ControlHandle)h;
}

static void show_alert_cstr(const char *msg) {
    Str255 pmsg;
    cstr_to_pstr(msg, pmsg);
    ParamText(pmsg, "\p", "\p", "\p");
    Alert(130, NULL);
}

static MenuHandle get_popup_menu_handle(ControlHandle popup, short fallback_menu_id) {
    if (!popup) return NULL;
    Handle data = (*popup)->contrlData;
    if (data) {
        PopupPrivateDataHandle ppd = (PopupPrivateDataHandle)data;
        if ((*ppd)->mHandle) {
            return (*ppd)->mHandle;
        }
    }
    MenuHandle mh = GetMenuHandle(fallback_menu_id);
    if (!mh) mh = GetMenu(fallback_menu_id);
    return mh;
}

static void populate_font_menu(DialogPtr dlg, const char *selected_font, int selected_size) {
    ControlHandle font_popup = dlg_get_ctrl(dlg, kSetFontPopup);
    MenuHandle mh = get_popup_menu_handle(font_popup, 203);
    if (mh) {
        short existing = CountMItems(mh);
        for (short i = existing; i >= 1; i--) {
            DeleteMenuItem(mh, i);
        }
        AppendMenu(mh, "\p(Default)");
        AppendResMenu(mh, 'FONT');
        CalcMenuSize(mh);

        short total = CountMItems(mh);
        short sel_idx = 1;
        if (selected_font && selected_font[0] != '\0') {
            for (short i = 2; i <= total; i++) {
                Str255 fp;
                char fc[64];
                GetMenuItemText(mh, i, fp);
                pstr_to_cstr(fp, fc, sizeof(fc));
                if (strcmp(fc, selected_font) == 0) {
                    sel_idx = i;
                    break;
                }
            }
        }
        if (font_popup) {
            SetControlMinimum(font_popup, 1);
            SetControlMaximum(font_popup, total > 0 ? total : 1);
            SetControlValue(font_popup, sel_idx);
        }
    }

    ControlHandle size_popup = dlg_get_ctrl(dlg, kSetFontSizePopup);
    if (size_popup) {
        short s_idx = 3; /* Default 12pt */
        for (int i = 0; i < 5; i++) {
            if (k_font_sizes[i] == selected_size) {
                s_idx = (short)(i + 1);
                break;
            }
        }
        SetControlMinimum(size_popup, 1);
        SetControlMaximum(size_popup, 5);
        SetControlValue(size_popup, s_idx);
    }
}

static void populate_model_menu(DialogPtr dlg, const char *selected_model) {
    ControlHandle popup = dlg_get_ctrl(dlg, kSetModelPopup);
    MenuHandle mh = get_popup_menu_handle(popup, 201);
    if (!mh) return;

    /* Clear existing items */
    short existing = CountMItems(mh);
    for (short i = existing; i >= 1; i--) {
        DeleteMenuItem(mh, i);
    }

    short sel_idx = 1;
    if (g_model_count == 0) {
        Str255 item_p;
        if (selected_model && selected_model[0] != '\0') {
            cstr_to_pstr(selected_model, item_p);
            AppendMenu(mh, "\p ");
            SetMenuItemText(mh, 1, item_p);
        } else {
            AppendMenu(mh, "\p(Fetch Models)");
        }
    } else {
        for (size_t i = 0; i < g_model_count; i++) {
            Str255 item_p;
            cstr_to_pstr(g_model_list[i], item_p);
            AppendMenu(mh, "\p ");
            SetMenuItemText(mh, (short)(i + 1), item_p);
            if (selected_model && strcmp(g_model_list[i], selected_model) == 0) {
                sel_idx = (short)(i + 1);
            }
        }
    }

    if (popup) {
        short total = CountMItems(mh);
        SetControlMinimum(popup, 1);
        SetControlMaximum(popup, total > 0 ? total : 1);
        SetControlValue(popup, sel_idx);
        Draw1Control(popup);
    }
}

static void read_temp_config_for_fetch(DialogPtr dlg, llm_config_t *tmp) {
    llm_config_init_defaults(tmp);
    ControlHandle ep_ctrl = dlg_get_ctrl(dlg, kSetEndpointPopup);
    short ep_val = ep_ctrl ? GetControlValue(ep_ctrl) : 3;
    if (ep_val >= 1 && ep_val <= 4) {
        tmp->endpoint = (llm_endpoint_t)(ep_val - 1);
    }
    dlg_get_text(dlg, kSetHostPort, tmp->host_port, sizeof(tmp->host_port));
    strncpy(tmp->api_key, g_apikey_real, sizeof(tmp->api_key) - 1);
    tmp->api_key[sizeof(tmp->api_key) - 1] = '\0';
}

static void handle_fetch_models(DialogPtr dlg, net_idle_fn idle_cb, void *idle_ctx) {
    llm_config_t tmp;
    read_temp_config_for_fetch(dlg, &tmp);

    jbuf_t req;
    if (!llm_build_models_request(&tmp, &req)) {
        jbuf_free(&req);
        show_alert_cstr("Invalid Host:Port format.");
        return;
    }

    SetCursor(*GetCursor(watchCursor));

    http_response_t resp;
    char err_msg[256] = {0};
    bool ok = http_client_send(tmp.host_port, req.data, req.len, &resp,
                               idle_cb, idle_ctx, err_msg, sizeof(err_msg));
    jbuf_free(&req);
    InitCursor();

    if (!ok) {
        show_alert_cstr(err_msg[0] ? err_msg : "Failed to connect to server.");
        return;
    }

    if (resp.status_code < 200 || resp.status_code >= 300) {
        char api_err[192] = {0};
        char alert_buf[256];
        if (resp.body && json_extract_error_message(resp.body, api_err, sizeof(api_err))) {
            snprintf(alert_buf, sizeof(alert_buf), "HTTP %d: %s", resp.status_code, api_err);
        } else {
            snprintf(alert_buf, sizeof(alert_buf), "Failed to fetch models (HTTP %d).", resp.status_code);
        }
        http_response_free(&resp);
        show_alert_cstr(alert_buf);
        return;
    }

    g_model_count = json_extract_models(resp.body ? resp.body : "",
                                        (char *)g_model_list,
                                        LLM_MAX_MODELS,
                                        LLM_MAX_MODEL_ID_LEN);
    http_response_free(&resp);

    if (g_model_count == 0) {
        show_alert_cstr("No models returned by /v1/models.");
        return;
    }

    populate_model_menu(dlg, g_model_list[0]);
}

bool ui_settings_show(llm_config_t *cfg, net_idle_fn idle_cb, void *idle_ctx) {
    if (!cfg) return false;

    DialogPtr dlg = GetNewDialog(129, NULL, (WindowPtr)-1L);
    if (!dlg) return false;

    SetPort(dlg);
    TextFont(applFont);

    /* Populate initial fields */
    ControlHandle ep_ctrl = dlg_get_ctrl(dlg, kSetEndpointPopup);
    if (ep_ctrl) {
        SetControlValue(ep_ctrl, (short)cfg->endpoint + 1);
    }

    dlg_set_text(dlg, kSetHostPort, cfg->host_port);
    strncpy(g_apikey_real, cfg->api_key, sizeof(g_apikey_real) - 1);
    g_apikey_real[sizeof(g_apikey_real) - 1] = '\0';
    {
        char stars[LLM_MAX_APIKEY_LEN];
        mask_str_for_len(strlen(g_apikey_real), stars, sizeof(stars));
        dlg_set_text(dlg, kSetApiKey, stars);
    }

    /* Convert UTF-8 system prompt to MacKorean for Classic Mac EditText */
    char sys_mk[256];
    utf8_to_mackorean(cfg->system_prompt, strlen(cfg->system_prompt),
                      sys_mk, sizeof(sys_mk));
    dlg_set_text(dlg, kSetSystemPrompt, sys_mk);

    dlg_set_text(dlg, kSetTemperature, cfg->temperature);

    char hist_buf[16];
    snprintf(hist_buf, sizeof(hist_buf), "%d", cfg->max_history_turns);
    dlg_set_text(dlg, kSetMaxHistory, hist_buf);

    ControlHandle chk_no_hist = dlg_get_ctrl(dlg, kSetNoHistoryChk);
    ControlHandle chk_follow  = dlg_get_ctrl(dlg, kSetFollowServerChk);
    ControlHandle chk_stream  = dlg_get_ctrl(dlg, kSetStreamingChk);
    if (chk_no_hist) SetControlValue(chk_no_hist, cfg->no_history ? 1 : 0);
    if (chk_follow)  SetControlValue(chk_follow,  cfg->follow_server ? 1 : 0);
    if (chk_stream)  SetControlValue(chk_stream,  cfg->streaming ? 1 : 0);

    populate_model_menu(dlg, cfg->model);
    populate_font_menu(dlg, cfg->font_name, cfg->font_size);

    ShowWindow(dlg);
    SetDialogDefaultItem(dlg, kSetOK);
    SetDialogCancelItem(dlg, kSetCancel);

    ModalFilterUPP filter_upp = NewModalFilterProc(settings_dialog_filter);

    bool accepted = false;
    short item_hit = 0;
    for (;;) {
        ModalDialog(filter_upp, &item_hit);
        if (item_hit == kSetOK) {
            accepted = true;
            break;
        } else if (item_hit == kSetCancel) {
            accepted = false;
            break;
        } else if (item_hit == kSetFetchBtn) {
            handle_fetch_models(dlg, idle_cb, idle_ctx);
        } else if (item_hit == kSetNoHistoryChk && chk_no_hist) {
            short v = GetControlValue(chk_no_hist) ? 0 : 1;
            SetControlValue(chk_no_hist, v);
            if (v && chk_follow) {
                SetControlValue(chk_follow, 0); /* Mutually exclusive */
            }
        } else if (item_hit == kSetFollowServerChk && chk_follow) {
            short v = GetControlValue(chk_follow) ? 0 : 1;
            SetControlValue(chk_follow, v);
            if (v && chk_no_hist) {
                SetControlValue(chk_no_hist, 0); /* Mutually exclusive */
            }
        } else if (item_hit == kSetStreamingChk && chk_stream) {
            short v = GetControlValue(chk_stream) ? 0 : 1;
            SetControlValue(chk_stream, v);
        }
    }

    DisposeRoutineDescriptor(filter_upp);

    if (accepted) {
        if (ep_ctrl) {
            short ep_val = GetControlValue(ep_ctrl);
            if (ep_val >= 1 && ep_val <= 4) {
                cfg->endpoint = (llm_endpoint_t)(ep_val - 1);
            }
        }

        dlg_get_text(dlg, kSetHostPort, cfg->host_port, sizeof(cfg->host_port));
        strncpy(cfg->api_key, g_apikey_real, sizeof(cfg->api_key) - 1);
        cfg->api_key[sizeof(cfg->api_key) - 1] = '\0';

        /* Read selected model from fetched list or popup control's menu */
        ControlHandle mod_ctrl = dlg_get_ctrl(dlg, kSetModelPopup);
        if (mod_ctrl) {
            short idx = GetControlValue(mod_ctrl);
            if (g_model_count > 0 && idx >= 1 && (size_t)idx <= g_model_count) {
                strncpy(cfg->model, g_model_list[idx - 1], sizeof(cfg->model) - 1);
                cfg->model[sizeof(cfg->model) - 1] = '\0';
            } else {
                MenuHandle mh = get_popup_menu_handle(mod_ctrl, 201);
                if (mh && idx >= 1 && idx <= CountMItems(mh)) {
                    Str255 mp;
                    char mc[LLM_MAX_MODEL_ID_LEN];
                    GetMenuItemText(mh, idx, mp);
                    pstr_to_cstr(mp, mc, sizeof(mc));
                    if (strcmp(mc, "(Fetch Models)") != 0) {
                        strncpy(cfg->model, mc, sizeof(cfg->model) - 1);
                        cfg->model[sizeof(cfg->model) - 1] = '\0';
                    }
                }
            }
        }

        /* Convert MacKorean system prompt back to UTF-8 */
        char sys_in_mk[256];
        dlg_get_text(dlg, kSetSystemPrompt, sys_in_mk, sizeof(sys_in_mk));
        mackorean_to_utf8(sys_in_mk, strlen(sys_in_mk),
                          cfg->system_prompt, sizeof(cfg->system_prompt));

        dlg_get_text(dlg, kSetTemperature, cfg->temperature, sizeof(cfg->temperature));

        char hbuf[16];
        dlg_get_text(dlg, kSetMaxHistory, hbuf, sizeof(hbuf));
        int parsed_h = atoi(hbuf);
        if (parsed_h < 0) parsed_h = 0;
        if (parsed_h > 32) parsed_h = 32;
        cfg->max_history_turns = parsed_h;

        cfg->no_history = chk_no_hist ? (GetControlValue(chk_no_hist) != 0) : false;
        cfg->follow_server = chk_follow ? (GetControlValue(chk_follow) != 0) : false;
        cfg->streaming = chk_stream ? (GetControlValue(chk_stream) != 0) : true;

        /* Read selected Font & Size */
        ControlHandle font_popup = dlg_get_ctrl(dlg, kSetFontPopup);
        if (font_popup) {
            short fidx = GetControlValue(font_popup);
            MenuHandle fmh = get_popup_menu_handle(font_popup, 203);
            if (fidx <= 1 || !fmh || fidx > CountMItems(fmh)) {
                cfg->font_name[0] = '\0';
            } else {
                Str255 fp;
                GetMenuItemText(fmh, fidx, fp);
                pstr_to_cstr(fp, cfg->font_name, sizeof(cfg->font_name));
            }
        }
        ControlHandle size_popup = dlg_get_ctrl(dlg, kSetFontSizePopup);
        if (size_popup) {
            short sidx = GetControlValue(size_popup);
            if (sidx >= 1 && sidx <= 5) {
                cfg->font_size = k_font_sizes[sidx - 1];
            }
        }
    }

    DisposeDialog(dlg);
    return accepted;
}
