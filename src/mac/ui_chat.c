/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "mac/ui_chat.h"
#include "mac/ui_settings.h"
#include "mac/ui_image.h"
#include "mac/prefs.h"
#include "core/korean_codec.h"
#include "core/sse_parser.h"
#include "net/http_client.h"

#include <Quickdraw.h>
#include <Controls.h>
#include <ControlDefinitions.h>
#include <TextEdit.h>
#include <Scrap.h>
#include <Gestalt.h>
#include <Drag.h>
#include <TextServices.h>
#include <TSMTE.h>
#include <Dialogs.h>
#include <Fonts.h>
#include <TextUtils.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#define kStatusBarHeight  22
#define kInputAreaHeight  62
#define kButtonBarHeight  30
#define kScrollWidth      16
#define kMargin           8
#define kMaxHistoryBytes  26000  /* Safe margin below Classic TextEdit 32KB limit */

static ui_chat_t *g_active_scroll_ui = NULL;

static void layout_rects(ui_chat_t *ui, short w, short h) {
    SetRect(&ui->status_rect, 0, 0, w, kStatusBarHeight);

    short hist_top = kStatusBarHeight + 4;
    short hist_bot = h - kButtonBarHeight - kInputAreaHeight - 10;
    if (hist_bot < hist_top + 40) hist_bot = hist_top + 40;

    SetRect(&ui->history_frame, kMargin, hist_top, w - kMargin - kScrollWidth, hist_bot);

    short in_top = hist_bot + 8;
    short in_bot = h - kButtonBarHeight - 6;
    if (in_bot < in_top + 28) in_bot = in_top + 28;
    SetRect(&ui->input_frame, kMargin, in_top, w - kMargin, in_bot);

    /* Position scrollbar */
    if (ui->vscroll) {
        MoveControl(ui->vscroll, ui->history_frame.right, ui->history_frame.top);
        SizeControl(ui->vscroll, kScrollWidth,
                    ui->history_frame.bottom - ui->history_frame.top);
    }

    /* Position bottom buttons: [Settings...] [Clear] [Image...]  [Think ▼] [Send] [grow] */
    short btn_top = h - kButtonBarHeight + 4;
    if (ui->btn_settings) {
        MoveControl(ui->btn_settings, kMargin, btn_top);
    }
    if (ui->btn_clear) {
        MoveControl(ui->btn_clear, kMargin + 86, btn_top);
    }
    if (ui->btn_image) {
        MoveControl(ui->btn_image, kMargin + 144, btn_top);
    }
    short send_left = w - kMargin - 18 - 68;
    if (ui->btn_send) {
        MoveControl(ui->btn_send, send_left, btn_top);
    }
    if (ui->popup_thinking) {
        MoveControl(ui->popup_thinking, send_left - 114, btn_top);
    }

    /* Update TextEdit view/dest rects */
    if (ui->history_te) {
        Rect r = ui->history_frame;
        InsetRect(&r, 4, 3);
        (*ui->history_te)->viewRect = r;
        (*ui->history_te)->destRect.left = r.left;
        (*ui->history_te)->destRect.right = r.right;
        TECalText(ui->history_te);
    }
    if (ui->input_te) {
        Rect r = ui->input_frame;
        InsetRect(&r, 4, 3);
        (*ui->input_te)->viewRect = r;
        (*ui->input_te)->destRect = r;
        TECalText(ui->input_te);
    }
}

static void sync_scrollbar(ui_chat_t *ui) {
    if (!ui->history_te || !ui->vscroll) return;
    TERec *te = *ui->history_te;
    short view_lines = (te->viewRect.bottom - te->viewRect.top) / te->lineHeight;
    short max_val = te->nLines - view_lines;
    if (max_val < 0) max_val = 0;

    short cur_val = (te->viewRect.top - te->destRect.top) / te->lineHeight;
    if (cur_val < 0) cur_val = 0;
    if (cur_val > max_val) cur_val = max_val;

    SetControlMaximum(ui->vscroll, max_val);
    SetControlValue(ui->vscroll, cur_val);
}

static void scroll_history_to_bottom(ui_chat_t *ui) {
    if (!ui->history_te || !ui->vscroll) return;
    sync_scrollbar(ui);
    short max_val = GetControlMaximum(ui->vscroll);
    short cur_val = GetControlValue(ui->vscroll);
    if (max_val > cur_val) {
        short dh = (short)((cur_val - max_val) * (*ui->history_te)->lineHeight);
        TEScroll(0, dh, ui->history_te);
        SetControlValue(ui->vscroll, max_val);
    }
}

static pascal void scroll_action_proc(ControlHandle ctrl, short part) {
    ui_chat_t *ui = g_active_scroll_ui;
    if (!ui || !ui->history_te) return;

    short delta = 0;
    short view_lines = ((*ui->history_te)->viewRect.bottom -
                        (*ui->history_te)->viewRect.top) /
                       (*ui->history_te)->lineHeight;
    if (view_lines < 1) view_lines = 1;

    switch (part) {
        case kControlUpButtonPart:   delta = -1; break;
        case kControlDownButtonPart: delta = 1; break;
        case kControlPageUpPart:     delta = -(view_lines - 1); break;
        case kControlPageDownPart:   delta = (view_lines - 1); break;
        default: return;
    }

    short old_val = GetControlValue(ctrl);
    short max_val = GetControlMaximum(ctrl);
    short new_val = old_val + delta;
    if (new_val < 0) new_val = 0;
    if (new_val > max_val) new_val = max_val;

    if (new_val != old_val) {
        SetControlValue(ctrl, new_val);
        TEScroll(0, (short)((old_val - new_val) * (*ui->history_te)->lineHeight),
                 ui->history_te);
    }
}

static void draw_status_bar(ui_chat_t *ui) {
    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);

    short saved_font = ui->win->txFont;
    short saved_size = ui->win->txSize;

    EraseRect(&ui->status_rect);
    MoveTo(0, ui->status_rect.bottom - 1);
    LineTo(ui->status_rect.right, ui->status_rect.bottom - 1);

    TextFont(applFont);
    TextSize(9);
    MoveTo(kMargin, 14);
    DrawText(ui->status_text, 0, (short)strlen(ui->status_text));

    TextFont(saved_font);
    TextSize(saved_size);
    SetPort(save_port);
}

static void init_tsm_for_input(ui_chat_t *ui) {
    /*
     * Attach TSMTE (kTSMTEInterfaceType) to styled input_te so Korean IME
     * composes characters inline directly inside the message input box.
     */
    ui->tsm_enabled = false;
    ui->tsm_doc = 0;

    long tsm_ver = 0, tsmte_attr = 0;
    if (Gestalt(gestaltTSMgrVersion, &tsm_ver) != noErr ||
        Gestalt(gestaltTSMTEAttr, &tsmte_attr) != noErr ||
        (tsmte_attr & (1L << gestaltTSMTEPresent)) == 0) {
        return;
    }

    InterfaceTypeList types;
    types[0] = kTSMTEInterfaceType;
    TSMDocumentID doc = NULL;
    TSMTERecHandle tsmte_rec = NULL;

    OSErr err = NewTSMDocument(1, types, &doc, (long)&tsmte_rec);
    if (err == noErr && doc != NULL && tsmte_rec != NULL) {
        (*tsmte_rec)->textH = ui->input_te;
        (*tsmte_rec)->preUpdateProc = NULL;
        (*tsmte_rec)->postUpdateProc = NULL;
        (*tsmte_rec)->updateFlag = kTSMTEAutoScroll;
        (*tsmte_rec)->refCon = 0;

        ui->tsm_doc = (long)doc;
        ui->tsm_enabled = true;
        ActivateTSMDocument(doc);
    }
}

static void apply_input_te_style(ui_chat_t *ui) {
    if (!ui || !ui->input_te) return;
    TextStyle st;
    memset(&st, 0, sizeof(st));
    st.tsFont = ui->chat_font;
    st.tsSize = ui->chat_size;
    st.tsFace = normal;
    long old_s = (*ui->input_te)->selStart;
    long old_e = (*ui->input_te)->selEnd;
    TESetSelect(0, (*ui->input_te)->teLength, ui->input_te);
    TESetStyle(doFont | doSize | doFace, &st, true, ui->input_te);
    TESetSelect(old_s, old_e, ui->input_te);
}

static void apply_chat_font(ui_chat_t *ui, const llm_config_t *cfg) {
    if (!ui || !ui->win || !cfg) return;
    short fnum = applFont;
    if (cfg->font_name[0] != '\0') {
        Str255 pname;
        size_t n = strlen(cfg->font_name);
        if (n > 255) n = 255;
        pname[0] = (unsigned char)n;
        memcpy(pname + 1, cfg->font_name, n);
        short resolved = 0;
        GetFNum(pname, &resolved);
        if (resolved != 0) {
            fnum = resolved;
        } else {
            /*
             * GetFNum returns 0 both for "not found" and for systemFont (ID 0,
             * e.g. Chicago or Seoul on Korean System 7.0). Verify via GetFontName.
             */
            Str255 sys_name;
            GetFontName(0, sys_name);
            if (sys_name[0] > 0 && EqualString(pname, sys_name, false, true)) {
                fnum = 0;
            }
        }
    }
    short fsize = (cfg->font_size >= 9 && cfg->font_size <= 24) ? (short)cfg->font_size : 12;

    ui->chat_font = fnum;
    ui->chat_size = fsize;

    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);
    TextFont(fnum);
    TextSize(fsize);
    TextFace(normal);

    FontInfo fi;
    GetFontInfo(&fi);
    short line_h = fi.ascent + fi.descent + fi.leading;
    if (line_h < fsize + 2) line_h = fsize + 2;

    if (ui->history_te) {
        (*ui->history_te)->txFont = fnum;
        (*ui->history_te)->txSize = fsize;
        (*ui->history_te)->txFace = normal;
        (*ui->history_te)->lineHeight = line_h;
        (*ui->history_te)->fontAscent = fi.ascent;
        TECalText(ui->history_te);
        sync_scrollbar(ui);
    }
    if (ui->input_te) {
        apply_input_te_style(ui);
        (*ui->input_te)->destRect = (*ui->input_te)->viewRect;
        TECalText(ui->input_te);
    }
    InvalRect(&ui->win->portRect);
    SetPort(save_port);
}

static void sync_thinking_control(ui_chat_t *ui, const llm_config_t *cfg) {
    if (!ui || !ui->popup_thinking || !cfg) return;
    bool supports = llm_model_supports_thinking(cfg->model);
    if (supports) {
        short val = (short)cfg->thinking + 1;
        if (val < 1 || val > 5) val = 1;
        SetControlValue(ui->popup_thinking, val);
        HiliteControl(ui->popup_thinking, 0);
    } else {
        SetControlValue(ui->popup_thinking, 1); /* Think: Auto */
        HiliteControl(ui->popup_thinking, 255); /* Dimmed / disabled */
    }
}

static bool drag_has_hfs_file(DragReference drag, ItemReference *item_out) {
    UInt16 count = 0;
    if (CountDragItems(drag, &count) != noErr || count == 0) {
        return false;
    }
    for (UInt16 i = 1; i <= count; i++) {
        ItemReference item = 0;
        if (GetDragItemReferenceNumber(drag, i, &item) == noErr) {
            FlavorFlags flags = 0;
            if (GetFlavorFlags(drag, item, flavorTypeHFS, &flags) == noErr) {
                if (item_out) *item_out = item;
                return true;
            }
        }
    }
    return false;
}

static pascal OSErr drag_tracking_handler(DragTrackingMessage message,
                                          WindowPtr win,
                                          void *refcon,
                                          DragReference drag) {
    ui_chat_t *ui = (ui_chat_t *)refcon;
    if (!ui || win != ui->win) return noErr;

    switch (message) {
        case kDragTrackingEnterWindow:
            if (!ui->busy && drag_has_hfs_file(drag, NULL)) {
                RgnHandle hilite_rgn = NewRgn();
                if (hilite_rgn) {
                    Rect r = win->portRect;
                    InsetRect(&r, 1, 1);
                    RectRgn(hilite_rgn, &r);
                    ShowDragHilite(drag, hilite_rgn, true);
                    DisposeRgn(hilite_rgn);
                    ui->drag_hilited = true;
                }
            }
            break;

        case kDragTrackingLeaveWindow:
            if (ui->drag_hilited) {
                HideDragHilite(drag);
                ui->drag_hilited = false;
            }
            break;

        default:
            break;
    }
    return noErr;
}

static pascal OSErr drag_receive_handler(WindowPtr win,
                                         void *refcon,
                                         DragReference drag) {
    ui_chat_t *ui = (ui_chat_t *)refcon;
    if (!ui || win != ui->win || ui->busy) return dragNotAcceptedErr;

    if (ui->drag_hilited) {
        HideDragHilite(drag);
        ui->drag_hilited = false;
    }

    ItemReference item = 0;
    if (!drag_has_hfs_file(drag, &item)) {
        return dragNotAcceptedErr;
    }

    HFSFlavor hfs;
    Size sz = sizeof(hfs);
    if (GetFlavorData(drag, item, flavorTypeHFS, &hfs, &sz, 0) != noErr) {
        return dragNotAcceptedErr;
    }

    llm_image_t dropped;
    char ierr[128] = {0};
    if (!ui_image_load_fsspec(&hfs.fileSpec, &dropped, ierr, sizeof(ierr))) {
        if (ierr[0] != '\0') {
            ui_chat_append_utf8(ui, "[Image Error] ", ierr);
        }
        return dragNotAcceptedErr;
    }

    if (ui->has_attached_img) {
        llm_image_free(&ui->attached_img);
    }
    ui->attached_img = dropped;
    ui->has_attached_img = true;

    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);
    if (ui->btn_image) {
        SetControlTitle(ui->btn_image, "\pImage [x]");
    }
    SetPort(save_port);

    char st[96];
    snprintf(st, sizeof(st), "Attached: %s", ui->attached_img.filename);
    ui_chat_set_status(ui, ui->cfg_ref, st);
    return noErr;
}

static void init_drag_manager(ui_chat_t *ui) {
    long attr = 0;
    if (Gestalt(gestaltDragMgrAttr, &attr) != noErr ||
        (attr & (1L << gestaltDragMgrPresent)) == 0) {
        return;
    }

    DragTrackingHandlerUPP track_upp = NewDragTrackingHandlerProc(drag_tracking_handler);
    DragReceiveHandlerUPP recv_upp   = NewDragReceiveHandlerProc(drag_receive_handler);
    if (!track_upp || !recv_upp) {
        if (track_upp) DisposeRoutineDescriptor(track_upp);
        if (recv_upp)  DisposeRoutineDescriptor(recv_upp);
        return;
    }

    if (InstallTrackingHandler(track_upp, ui->win, ui) == noErr &&
        InstallReceiveHandler(recv_upp, ui->win, ui) == noErr) {
        ui->drag_track_upp = (void *)track_upp;
        ui->drag_recv_upp  = (void *)recv_upp;
        ui->drag_enabled   = true;
    } else {
        RemoveTrackingHandler(track_upp, ui->win);
        RemoveReceiveHandler(recv_upp, ui->win);
        DisposeRoutineDescriptor(track_upp);
        DisposeRoutineDescriptor(recv_upp);
    }
}

bool ui_chat_create(ui_chat_t *ui, const llm_config_t *cfg) {
    memset(ui, 0, sizeof(*ui));
    ui->cfg_ref = cfg;

    ui->win = GetNewWindow(128, NULL, (WindowPtr)-1L);
    if (!ui->win) return false;

    SetPort(ui->win);
    TextFont(applFont);
    TextSize(12);

    Rect r = ui->win->portRect;
    short w = r.right - r.left;
    short h = r.bottom - r.top;

    Rect dummy = { 0, 0, 20, 80 };
    ui->vscroll        = NewControl(ui->win, &dummy, "\p", true, 0, 0, 0, scrollBarProc, 0);
    ui->btn_settings   = NewControl(ui->win, &dummy, "\pSettings...", true, 0, 0, 1, pushButProc, 0);
    SizeControl(ui->btn_settings, 80, 20);
    ui->btn_clear      = NewControl(ui->win, &dummy, "\pClear", true, 0, 0, 1, pushButProc, 0);
    SizeControl(ui->btn_clear, 52, 20);
    ui->btn_image      = NewControl(ui->win, &dummy, "\pImage...", true, 0, 0, 1, pushButProc, 0);
    SizeControl(ui->btn_image, 68, 20);
    ui->popup_thinking = GetNewControl(202, ui->win);
    if (ui->popup_thinking) {
        SizeControl(ui->popup_thinking, 108, 20);
    }
    ui->btn_send       = NewControl(ui->win, &dummy, "\pSend", true, 0, 0, 1, pushButProc, 0);
    SizeControl(ui->btn_send, 68, 20);

    Rect te_init = { 30, 12, 200, 440 };
    ui->history_te = TENew(&te_init, &te_init);
    ui->input_te   = TEStyleNew(&te_init, &te_init);
    if (!ui->history_te || !ui->input_te) {
        ui_chat_destroy(ui);
        return false;
    }

    TEAutoView(true, ui->history_te);
    TEAutoView(true, ui->input_te);
    (*ui->history_te)->txFont = applFont;
    (*ui->history_te)->txSize = 12;

    layout_rects(ui, w, h);
    init_tsm_for_input(ui);
    init_drag_manager(ui);
    apply_chat_font(ui, cfg);
    TEActivate(ui->input_te);
    sync_thinking_control(ui, cfg);

    ui_chat_set_status(ui, cfg, "Ready");
    ShowWindow(ui->win);
    return true;
}

void ui_chat_destroy(ui_chat_t *ui) {
    if (!ui) return;
    if (ui->drag_enabled && ui->win) {
        if (ui->drag_track_upp) {
            RemoveTrackingHandler((DragTrackingHandlerUPP)ui->drag_track_upp, ui->win);
            DisposeRoutineDescriptor((DragTrackingHandlerUPP)ui->drag_track_upp);
            ui->drag_track_upp = NULL;
        }
        if (ui->drag_recv_upp) {
            RemoveReceiveHandler((DragReceiveHandlerUPP)ui->drag_recv_upp, ui->win);
            DisposeRoutineDescriptor((DragReceiveHandlerUPP)ui->drag_recv_upp);
            ui->drag_recv_upp = NULL;
        }
        ui->drag_enabled = false;
    }
    if (ui->has_attached_img) {
        llm_image_free(&ui->attached_img);
        ui->has_attached_img = false;
    }
    if (ui->tsm_enabled && ui->tsm_doc) {
        DeactivateTSMDocument((TSMDocumentID)ui->tsm_doc);
        DeleteTSMDocument((TSMDocumentID)ui->tsm_doc);
        ui->tsm_doc = 0;
        ui->tsm_enabled = false;
    }
    if (ui->history_te) {
        TEDispose(ui->history_te);
        ui->history_te = NULL;
    }
    if (ui->input_te) {
        TEDispose(ui->input_te);
        ui->input_te = NULL;
    }
    if (ui->win) {
        DisposeWindow(ui->win);
        ui->win = NULL;
    }
}

void ui_chat_set_status(ui_chat_t *ui, const llm_config_t *cfg, const char *state_msg) {
    const char *ep = cfg ? llm_endpoint_name(cfg->endpoint) : "-";
    const char *mod = (cfg && cfg->model[0]) ? cfg->model : "(no model)";
    const char *hmode = "N-turns";
    if (cfg) {
        if (cfg->no_history) hmode = "NoHist";
        else if (cfg->follow_server) hmode = (cfg->endpoint == LLM_EP_LMSTUDIO) ? "Stateful" : "Server";
    }
    snprintf(ui->status_text, sizeof(ui->status_text),
             "[%s] %s (%s | %s) - %s",
             ep, mod, hmode, net_backend_name(), state_msg ? state_msg : "");
    if (ui->win) {
        draw_status_bar(ui);
    }
}

static void trim_history_if_needed(ui_chat_t *ui, size_t incoming_len) {
    if (!ui->history_te) return;
    long cur_len = (*ui->history_te)->teLength;
    if (cur_len + (long)incoming_len <= kMaxHistoryBytes) {
        return;
    }
    long to_cut = (cur_len + (long)incoming_len) - (kMaxHistoryBytes - 4096);
    if (to_cut < 0) to_cut = 0;
    if (to_cut > cur_len) to_cut = cur_len;

    /* Align cut to next CR boundary so we never split a 2-byte Korean char */
    Handle htext = (*ui->history_te)->hText;
    HLock(htext);
    const char *p = *htext;
    while (to_cut < cur_len && p[to_cut] != '\r') {
        to_cut++;
    }
    if (to_cut < cur_len && p[to_cut] == '\r') {
        to_cut++;
    }
    HUnlock(htext);

    TESetSelect(0, to_cut, ui->history_te);
    TEDelete(ui->history_te);
}

void ui_chat_append_utf8(ui_chat_t *ui, const char *prefix_ascii, const char *utf8_text) {
    if (!ui || !ui->history_te || !utf8_text) return;

    size_t ulen = strlen(utf8_text);
    size_t mk_cap = ulen * 2 + 16;
    char *mk_buf = (char *)malloc(mk_cap);
    if (!mk_buf) return;

    size_t mk_len = utf8_to_mackorean(utf8_text, ulen, mk_buf, mk_cap);

    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);

    size_t pre_len = prefix_ascii ? strlen(prefix_ascii) : 0;
    trim_history_if_needed(ui, pre_len + mk_len + 4);

    long end_pos = (*ui->history_te)->teLength;
    TESetSelect(end_pos, end_pos, ui->history_te);

    if (end_pos > 0) {
        TEInsert("\r\r", 2, ui->history_te);
    }
    if (pre_len > 0) {
        TEInsert(prefix_ascii, (long)pre_len, ui->history_te);
    }
    if (mk_len > 0) {
        TEInsert(mk_buf, (long)mk_len, ui->history_te);
    }

    scroll_history_to_bottom(ui);
    SetPort(save_port);
    free(mk_buf);
}

static void clear_attached_image(ui_chat_t *ui) {
    if (ui->has_attached_img) {
        llm_image_free(&ui->attached_img);
        ui->has_attached_img = false;
    }
    if (ui->btn_image) {
        SetControlTitle(ui->btn_image, "\pImage...");
    }
}

void ui_chat_clear(ui_chat_t *ui, llm_session_t *sess) {
    if (sess) {
        llm_session_clear(sess);
    }
    if (ui) {
        clear_attached_image(ui);
    }
    if (ui && ui->history_te) {
        GrafPtr save_port;
        GetPort(&save_port);
        SetPort(ui->win);
        TESetSelect(0, (*ui->history_te)->teLength, ui->history_te);
        TEDelete(ui->history_te);
        sync_scrollbar(ui);
        SetPort(save_port);
    }
}

static void draw_grow_box_only(WindowPtr win) {
    if (!win) return;
    RgnHandle old_clip = NewRgn();
    if (old_clip) {
        GetClip(old_clip);
        Rect grow_rect;
        SetRect(&grow_rect,
                win->portRect.right - 15,
                win->portRect.bottom - 15,
                win->portRect.right,
                win->portRect.bottom);
        ClipRect(&grow_rect);
        DrawGrowIcon(win);
        SetClip(old_clip);
        DisposeRgn(old_clip);
    }
}

void ui_chat_update(ui_chat_t *ui) {
    if (!ui || !ui->win) return;
    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);

    BeginUpdate(ui->win);
    EraseRect(&ui->win->portRect);

    draw_status_bar(ui);

    FrameRect(&ui->history_frame);
    FrameRect(&ui->input_frame);

    TextFont(ui->chat_font);
    TextSize(ui->chat_size);
    TextFace(normal);

    if (ui->history_te) {
        TEUpdate(&ui->history_frame, ui->history_te);
    }
    if (ui->input_te) {
        TEUpdate(&ui->input_frame, ui->input_te);
    }

    UpdateControls(ui->win, ui->win->visRgn);

    /* Draw default button ring around Send */
    if (ui->btn_send) {
        Rect r = (*ui->btn_send)->contrlRect;
        InsetRect(&r, -4, -4);
        PenSize(3, 3);
        FrameRoundRect(&r, 16, 16);
        PenNormal();
    }

    draw_grow_box_only(ui->win);
    EndUpdate(ui->win);
    SetPort(save_port);
}

static void focus_input_te(ui_chat_t *ui) {
    if (!ui || !ui->win) return;
    if (ui->history_focused) {
        if (ui->history_te) {
            long end = (*ui->history_te)->teLength;
            TESetSelect(end, end, ui->history_te);
            TEDeactivate(ui->history_te);
        }
        if (ui->input_te) {
            TEActivate(ui->input_te);
        }
        if (ui->tsm_enabled && ui->tsm_doc) {
            ActivateTSMDocument((TSMDocumentID)ui->tsm_doc);
        }
        ui->history_focused = false;
    }
}

static void focus_history_te(ui_chat_t *ui) {
    if (!ui || !ui->win) return;
    if (!ui->history_focused) {
        if (ui->tsm_enabled && ui->tsm_doc) {
            FixTSMDocument((TSMDocumentID)ui->tsm_doc);
            DeactivateTSMDocument((TSMDocumentID)ui->tsm_doc);
        }
        if (ui->input_te) {
            TEDeactivate(ui->input_te);
        }
        if (ui->history_te) {
            TEActivate(ui->history_te);
        }
        ui->history_focused = true;
    }
}

void ui_chat_activate(ui_chat_t *ui, bool active) {
    if (!ui || !ui->win) return;
    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);

    if (active) {
        if (ui->history_focused) {
            if (ui->history_te) TEActivate(ui->history_te);
        } else {
            if (ui->input_te) TEActivate(ui->input_te);
            if (ui->tsm_enabled && ui->tsm_doc) {
                ActivateTSMDocument((TSMDocumentID)ui->tsm_doc);
            }
        }
        if (ui->vscroll) ShowControl(ui->vscroll);
    } else {
        if (ui->history_te) TEDeactivate(ui->history_te);
        if (ui->input_te) TEDeactivate(ui->input_te);
        if (ui->tsm_enabled && ui->tsm_doc) {
            DeactivateTSMDocument((TSMDocumentID)ui->tsm_doc);
        }
        if (ui->vscroll) HideControl(ui->vscroll);
    }
    draw_grow_box_only(ui->win);
    SetPort(save_port);
}

void ui_chat_idle(ui_chat_t *ui) {
    if (!ui || ui->busy) return;
    if (ui->history_focused) {
        if (ui->history_te) TEIdle(ui->history_te);
    } else {
        if (ui->input_te) TEIdle(ui->input_te);
    }
}

void ui_chat_resize(ui_chat_t *ui, short width, short height) {
    if (!ui || !ui->win) return;
    if (width < 440) width = 440;
    if (height < 220) height = 220;

    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);
    SizeWindow(ui->win, width, height, true);
    layout_rects(ui, width, height);
    sync_scrollbar(ui);
    InvalRect(&ui->win->portRect);
    SetPort(save_port);
}

typedef struct {
    ui_chat_t    *ui;
    sse_parser_t *parser;
    long          placeholder_start;
    bool          placeholder_active;
    bool          showing_thinking;
} stream_ui_ctx_t;

static void stream_replace_placeholder(stream_ui_ctx_t *sctx, const char *utf8_status) {
    ui_chat_t *ui = sctx->ui;
    if (!ui || !ui->history_te || !sctx->placeholder_active) return;

    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);

    long cur_end = (*ui->history_te)->teLength;
    if (sctx->placeholder_start <= cur_end) {
        TESetSelect(sctx->placeholder_start, cur_end, ui->history_te);
        TEDelete(ui->history_te);
    }

    if (utf8_status && utf8_status[0] != '\0') {
        char mk[128];
        size_t mk_len = utf8_to_mackorean(utf8_status, strlen(utf8_status), mk, sizeof(mk));
        if (mk_len > 0) {
            TEInsert(mk, (long)mk_len, ui->history_te);
        }
    }
    scroll_history_to_bottom(ui);
    SetPort(save_port);
}

static void on_sse_thinking_cb(void *ctx) {
    stream_ui_ctx_t *sctx = (stream_ui_ctx_t *)ctx;
    if (!sctx || !sctx->placeholder_active || sctx->showing_thinking) return;
    sctx->showing_thinking = true;
    /* Replace "답변 준비중..." in-place with "생각중..." */
    stream_replace_placeholder(sctx, "\xEC\x83\x9D\xEA\xB0\x81\xEC\xA4\x91...");
}

static void on_sse_delta_cb(const char *utf8_delta, size_t len, void *ctx) {
    stream_ui_ctx_t *sctx = (stream_ui_ctx_t *)ctx;
    if (!sctx || !sctx->ui || !sctx->ui->history_te || len == 0) return;

    if (sctx->placeholder_active) {
        stream_replace_placeholder(sctx, "");
        sctx->placeholder_active = false;
    }

    size_t mk_cap = len * 2 + 8;
    char *mk = (char *)malloc(mk_cap);
    if (!mk) return;
    size_t mk_len = utf8_to_mackorean(utf8_delta, len, mk, mk_cap);

    if (mk_len > 0) {
        ui_chat_t *ui = sctx->ui;
        GrafPtr save_port;
        GetPort(&save_port);
        SetPort(ui->win);

        trim_history_if_needed(ui, mk_len);
        long end_pos = (*ui->history_te)->teLength;
        TESetSelect(end_pos, end_pos, ui->history_te);
        TEInsert(mk, (long)mk_len, ui->history_te);
        scroll_history_to_bottom(ui);
        SetPort(save_port);
    }
    free(mk);
}

static bool on_tcp_stream_chunk_cb(const char *chunk, size_t len, void *ctx) {
    stream_ui_ctx_t *sctx = (stream_ui_ctx_t *)ctx;
    if (!sctx || !sctx->parser) return false;
    sse_parser_feed(sctx->parser, chunk, len);
    return true;
}

static void send_current_input(ui_chat_t *ui, llm_config_t *cfg, llm_session_t *sess,
                               net_idle_fn idle_cb, void *idle_ctx) {
    if (!ui || !ui->input_te || ui->busy) return;

    /* Commit any in-progress inline Korean Hangul syllable before reading text */
    if (ui->tsm_enabled && ui->tsm_doc) {
        FixTSMDocument((TSMDocumentID)ui->tsm_doc);
    }

    long in_len = (*ui->input_te)->teLength;
    if (in_len <= 0) return;

    if (cfg->model[0] == '\0') {
        ui_chat_append_utf8(ui, "[System] ", "Please open Settings and select a model first.");
        return;
    }

    char *mk_in = (char *)malloc((size_t)in_len + 1);
    if (!mk_in) return;
    Handle htext = (*ui->input_te)->hText;
    HLock(htext);
    memcpy(mk_in, *htext, (size_t)in_len);
    HUnlock(htext);
    mk_in[in_len] = '\0';

    size_t u8_cap = (size_t)in_len * 3 + 16;
    char *u8_in = (char *)malloc(u8_cap);
    if (!u8_in) {
        free(mk_in);
        return;
    }
    mackorean_to_utf8(mk_in, (size_t)in_len, u8_in, u8_cap);
    free(mk_in);

    /* Clear input field and preserve selected font style on empty TEStyleNew */
    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);
    TextFont(ui->chat_font);
    TextSize(ui->chat_size);
    TESetSelect(0, (*ui->input_te)->teLength, ui->input_te);
    TEDelete(ui->input_te);
    apply_input_te_style(ui);
    SetPort(save_port);

    if (ui->has_attached_img) {
        char tag[96];
        snprintf(tag, sizeof(tag), "You [Image: %s]: ",
                 ui->attached_img.filename[0] ? ui->attached_img.filename : "attached");
        ui_chat_append_utf8(ui, tag, u8_in);
    } else {
        ui_chat_append_utf8(ui, "You: ", u8_in);
    }

    bool is_img_gen = (strncmp(u8_in, "/image ", 7) == 0 && u8_in[7] != '\0');

    jbuf_t req;
    bool built = false;
    if (is_img_gen) {
        built = llm_build_image_gen_request(cfg, u8_in + 7, &req);
    } else {
        built = llm_build_chat_request_ex(cfg, sess, u8_in,
                                          ui->has_attached_img ? &ui->attached_img : NULL,
                                          &req);
    }
    if (!built) {
        jbuf_free(&req);
        free(u8_in);
        ui_chat_append_utf8(ui, "[Error] ", "Failed to build HTTP request (check Host:Port).");
        return;
    }

    if (ui->has_attached_img) {
        clear_attached_image(ui);
    }

    ui->busy = true;
    ui_chat_set_status(ui, cfg, "Waiting for response... (Cmd+. to cancel)");
    SetCursor(*GetCursor(watchCursor));

    /* ---- Streaming path (default ON for regular chat) ---- */
    if (!is_img_gen && cfg->streaming) {
        /* Insert "AI: " + placeholder "답변 준비중..." and remember its start offset */
        GrafPtr sp;
        GetPort(&sp);
        SetPort(ui->win);
        trim_history_if_needed(ui, 64);
        long end_pos = (*ui->history_te)->teLength;
        TESetSelect(end_pos, end_pos, ui->history_te);
        if (end_pos > 0) {
            TEInsert("\r\r", 2, ui->history_te);
        }
        TEInsert("AI: ", 4, ui->history_te);
        long ph_start = (*ui->history_te)->teLength;
        SetPort(sp);

        sse_parser_t parser;
        stream_ui_ctx_t sctx;
        memset(&sctx, 0, sizeof(sctx));
        sctx.ui = ui;
        sctx.parser = &parser;
        sctx.placeholder_start = ph_start;
        sctx.placeholder_active = true;
        sctx.showing_thinking = false;

        /* Show initial "답변 준비중..." */
        stream_replace_placeholder(&sctx, "\xEB\x8B\xB5\xEB\xB3\x80 \xEC\xA4\x80\xEB\xB9\x84\xEC\xA4\x91...");

        sse_parser_init(&parser, cfg, on_sse_delta_cb, on_sse_thinking_cb, &sctx);

        char err_msg[256] = {0};
        bool ok = http_client_stream(cfg->host_port, req.data, req.len,
                                     on_tcp_stream_chunk_cb, &sctx,
                                     idle_cb, idle_ctx, err_msg, sizeof(err_msg));
        jbuf_free(&req);
        sse_parser_finish(&parser);
        InitCursor();
        ui->busy = false;

        if (!ok && !parser.got_any_delta) {
            stream_replace_placeholder(&sctx, err_msg[0] ? err_msg : "[Network Error]");
            ui_chat_set_status(ui, cfg, "Error");
        } else if (parser.http_status >= 400) {
            char api_err[192] = {0};
            char show_err[256];
            if (parser.raw_err_body.data &&
                json_extract_error_message(parser.raw_err_body.data, api_err, sizeof(api_err))) {
                snprintf(show_err, sizeof(show_err), "[HTTP %d] %s", parser.http_status, api_err);
            } else {
                snprintf(show_err, sizeof(show_err), "[HTTP Error %d]", parser.http_status);
            }
            stream_replace_placeholder(&sctx, show_err);
            ui_chat_set_status(ui, cfg, "Error");
        } else {
            if (sctx.placeholder_active) {
                stream_replace_placeholder(&sctx, "(empty response)");
            }
            const char *reply_u8 = parser.full_reply.data ? parser.full_reply.data : "";
            if (!cfg->no_history && reply_u8[0] != '\0') {
                llm_session_append(sess, true, u8_in);
                llm_session_append(sess, false, reply_u8);
                if (parser.response_id[0] != '\0') {
                    llm_session_set_response_id(sess, parser.response_id);
                }
            }
            /* Check for embedded Data URI image inside streamed reply */
            llm_image_t rx_img;
            if (reply_u8[0] != '\0' && llm_extract_response_image(reply_u8, &rx_img)) {
                char saved_name[64] = {0};
                char note[160];
                if (ui_image_save_and_preview(&rx_img, saved_name, sizeof(saved_name))) {
                    snprintf(note, sizeof(note), "Embedded image (%u KB) saved: %s",
                             (unsigned int)((rx_img.len + 1023u) / 1024u), saved_name);
                    ui_chat_append_utf8(ui, "[Image] ", note);
                }
                llm_image_free(&rx_img);
            }
            ui_chat_set_status(ui, cfg, "Ready");
        }

        sse_parser_free(&parser);
        free(u8_in);
        return;
    }

    /* ---- Non-streaming / Image Generation path ---- */
    http_response_t resp;
    char err_msg[256] = {0};
    bool ok = http_client_send(cfg->host_port, req.data, req.len, &resp,
                               idle_cb, idle_ctx, err_msg, sizeof(err_msg));
    jbuf_free(&req);
    InitCursor();
    ui->busy = false;

    if (!ok) {
        ui_chat_append_utf8(ui, "[Network Error] ", err_msg[0] ? err_msg : "Connection failed.");
        ui_chat_set_status(ui, cfg, "Error");
        free(u8_in);
        return;
    }

    /* Check for received image in /v1/images/generations or embedded Base64 Data URI */
    llm_image_t rx_img;
    bool has_rx_img = false;
    if (resp.status_code >= 200 && resp.status_code < 300 && resp.body) {
        has_rx_img = llm_extract_response_image(resp.body, &rx_img);
    }

    if (is_img_gen) {
        if (has_rx_img) {
            char saved_name[64] = {0};
            char note[160];
            if (ui_image_save_and_preview(&rx_img, saved_name, sizeof(saved_name))) {
                snprintf(note, sizeof(note), "Image received (%u KB) -> Saved: %s",
                         (unsigned int)((rx_img.len + 1023u) / 1024u), saved_name);
            } else {
                snprintf(note, sizeof(note), "Image received (%u KB, save cancelled).",
                         (unsigned int)((rx_img.len + 1023u) / 1024u));
            }
            ui_chat_append_utf8(ui, "AI [Image]: ", note);
            llm_image_free(&rx_img);
            ui_chat_set_status(ui, cfg, "Ready");
        } else {
            ui_chat_append_utf8(ui, "[API Error] ", "Image generation failed or no b64_json returned.");
            ui_chat_set_status(ui, cfg, "Error");
        }
        http_response_free(&resp);
        free(u8_in);
        return;
    }

    size_t reply_cap = resp.body_len + 256;
    if (reply_cap < 4096) reply_cap = 4096;
    char *reply_u8 = (char *)malloc(reply_cap);
    char new_resp_id[LLM_MAX_RESP_ID_LEN] = {0};

    if (!reply_u8) {
        if (has_rx_img) llm_image_free(&rx_img);
        http_response_free(&resp);
        free(u8_in);
        ui_chat_append_utf8(ui, "[Error] ", "Out of memory.");
        ui_chat_set_status(ui, cfg, "Error");
        return;
    }

    bool parsed = llm_parse_chat_response(cfg, resp.status_code,
                                          resp.body ? resp.body : "",
                                          reply_u8, reply_cap,
                                          new_resp_id, sizeof(new_resp_id),
                                          err_msg, sizeof(err_msg));
    http_response_free(&resp);

    if (parsed) {
        ui_chat_append_utf8(ui, "AI: ", reply_u8);
        if (!cfg->no_history) {
            llm_session_append(sess, true, u8_in);
            llm_session_append(sess, false, reply_u8);
            if (new_resp_id[0] != '\0') {
                llm_session_set_response_id(sess, new_resp_id);
            }
        }
        if (has_rx_img) {
            char saved_name[64] = {0};
            char note[160];
            if (ui_image_save_and_preview(&rx_img, saved_name, sizeof(saved_name))) {
                snprintf(note, sizeof(note), "Embedded image (%u KB) saved: %s",
                         (unsigned int)((rx_img.len + 1023u) / 1024u), saved_name);
                ui_chat_append_utf8(ui, "[Image] ", note);
            }
            llm_image_free(&rx_img);
        }
        ui_chat_set_status(ui, cfg, "Ready");
    } else {
        if (has_rx_img) llm_image_free(&rx_img);
        ui_chat_append_utf8(ui, "[API Error] ", err_msg[0] ? err_msg : "Parse failed.");
        ui_chat_set_status(ui, cfg, "Error");
    }

    free(reply_u8);
    free(u8_in);
}

void ui_chat_open_settings(ui_chat_t *ui, llm_config_t *cfg, llm_session_t *sess,
                           net_idle_fn idle_cb, void *idle_ctx) {
    llm_endpoint_t old_ep = cfg->endpoint;
    char old_model[LLM_MAX_MODEL_ID_LEN];
    strncpy(old_model, cfg->model, sizeof(old_model) - 1);
    old_model[sizeof(old_model) - 1] = '\0';

    if (ui->tsm_enabled && ui->tsm_doc) {
        FixTSMDocument((TSMDocumentID)ui->tsm_doc);
        DeactivateTSMDocument((TSMDocumentID)ui->tsm_doc);
    }

    bool saved = ui_settings_show(cfg, idle_cb, idle_ctx);

    if (ui->tsm_enabled && ui->tsm_doc) {
        ActivateTSMDocument((TSMDocumentID)ui->tsm_doc);
    }

    if (saved) {
        prefs_save(cfg);
        /* Reset LM Studio stateful chain if endpoint or model changed */
        if (cfg->endpoint != old_ep || strcmp(cfg->model, old_model) != 0) {
            llm_session_set_response_id(sess, "");
        }
        apply_chat_font(ui, cfg);
        sync_thinking_control(ui, cfg);
        ui_chat_set_status(ui, cfg, "Settings saved");
    }
}

void ui_chat_handle_click(ui_chat_t *ui, EventRecord *ev,
                          llm_config_t *cfg, llm_session_t *sess,
                          net_idle_fn idle_cb, void *idle_ctx) {
    if (!ui || !ui->win) return;
    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);

    Point pt = ev->where;
    GlobalToLocal(&pt);

    ControlHandle ctrl = NULL;
    short part = FindControl(pt, ui->win, &ctrl);
    if (ctrl != NULL) {
        if (ctrl == ui->vscroll) {
            if (part == kControlIndicatorPart) {
                short old_val = GetControlValue(ctrl);
                if (TrackControl(ctrl, pt, NULL) != 0) {
                    short new_val = GetControlValue(ctrl);
                    if (new_val != old_val) {
                        TEScroll(0, (short)((old_val - new_val) * (*ui->history_te)->lineHeight),
                                 ui->history_te);
                    }
                }
            } else {
                g_active_scroll_ui = ui;
                ControlActionUPP upp = NewControlActionProc(scroll_action_proc);
                TrackControl(ctrl, pt, upp);
                DisposeRoutineDescriptor(upp);
                g_active_scroll_ui = NULL;
            }
        } else if (ctrl == ui->popup_thinking) {
            /* Classic Mac OS popupMenuProc requires (ControlActionUPP)-1L */
            if (TrackControl(ctrl, pt, (ControlActionUPP)-1L) != 0) {
                short val = GetControlValue(ctrl);
                if (val >= 1 && val <= 5) {
                    cfg->thinking = (llm_thinking_t)(val - 1);
                    prefs_save(cfg);
                }
            }
        } else if (TrackControl(ctrl, pt, NULL) != 0) {
            if (ctrl == ui->btn_send) {
                send_current_input(ui, cfg, sess, idle_cb, idle_ctx);
            } else if (ctrl == ui->btn_clear) {
                ui_chat_clear(ui, sess);
                ui_chat_set_status(ui, cfg, "Cleared");
            } else if (ctrl == ui->btn_image) {
                if (ui->has_attached_img) {
                    clear_attached_image(ui);
                    ui_chat_set_status(ui, cfg, "Image detached");
                } else {
                    char ierr[128] = {0};
                    if (ui_image_pick_file(&ui->attached_img, ierr, sizeof(ierr))) {
                        ui->has_attached_img = true;
                        SetControlTitle(ui->btn_image, "\pImage [x]");
                        char st[96];
                        snprintf(st, sizeof(st), "Attached: %s", ui->attached_img.filename);
                        ui_chat_set_status(ui, cfg, st);
                    } else if (ierr[0] != '\0') {
                        ui_chat_append_utf8(ui, "[Image Error] ", ierr);
                    }
                }
            } else if (ctrl == ui->btn_settings) {
                ui_chat_open_settings(ui, cfg, sess, idle_cb, idle_ctx);
            }
        }
    } else if (PtInRect(pt, &ui->input_frame)) {
        focus_input_te(ui);
        bool extend = ((ev->modifiers & shiftKey) != 0);
        TEClick(pt, extend, ui->input_te);
    } else if (PtInRect(pt, &ui->history_frame)) {
        focus_history_te(ui);
        bool extend = ((ev->modifiers & shiftKey) != 0);
        TEClick(pt, extend, ui->history_te);
    }

    SetPort(save_port);
}

void ui_chat_handle_key(ui_chat_t *ui, EventRecord *ev,
                        llm_config_t *cfg, llm_session_t *sess,
                        net_idle_fn idle_cb, void *idle_ctx) {
    if (!ui || !ui->input_te || ui->busy) return;
    if (ui->history_focused) {
        GrafPtr sp;
        GetPort(&sp);
        SetPort(ui->win);
        focus_input_te(ui);
        SetPort(sp);
    }

    char ch = (char)(ev->message & charCodeMask);

    if (ch == '\r' || ch == 0x03) {
        /* Shift+Return inserts newline; plain Return/Enter sends message */
        if ((ev->modifiers & shiftKey) != 0 && ch == '\r') {
            GrafPtr save_port;
            GetPort(&save_port);
            SetPort(ui->win);
            TEKey('\r', ui->input_te);
            SetPort(save_port);
        } else {
            send_current_input(ui, cfg, sess, idle_cb, idle_ctx);
        }
        return;
    }

    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);
    TEKey(ch, ui->input_te);
    SetPort(save_port);
}

void ui_chat_edit_command(ui_chat_t *ui, short menu_item) {
    if (!ui || !ui->input_te) return;
    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(ui->win);

    switch (menu_item) {
        case 3: /* Cut */
            if (!ui->history_focused) {
                TECut(ui->input_te);
                ZeroScrap();
                TEToScrap();
            }
            break;
        case 4: /* Copy */
            if (ui->history_focused ||
                (*ui->history_te)->selEnd > (*ui->history_te)->selStart) {
                TECopy(ui->history_te);
            } else {
                TECopy(ui->input_te);
            }
            ZeroScrap();
            TEToScrap();
            break;
        case 5: /* Paste */
            focus_input_te(ui);
            TEFromScrap();
            TEPaste(ui->input_te);
            break;
        case 6: /* Clear */
            if (!ui->history_focused) {
                TEDelete(ui->input_te);
            }
            break;
        case 8: /* Select All */
            if (ui->history_focused && ui->history_te) {
                TESetSelect(0, (*ui->history_te)->teLength, ui->history_te);
            } else if (ui->input_te) {
                if (ui->tsm_enabled && ui->tsm_doc) {
                    FixTSMDocument((TSMDocumentID)ui->tsm_doc);
                }
                TESetSelect(0, (*ui->input_te)->teLength, ui->input_te);
            }
            break;
        default:
            break;
    }
    SetPort(save_port);
}
