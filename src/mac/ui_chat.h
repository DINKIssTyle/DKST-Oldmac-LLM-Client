/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef UI_CHAT_H
#define UI_CHAT_H

#include <Windows.h>
#include <Controls.h>
#include <TextEdit.h>
#include <Events.h>
#include <stdbool.h>

#include "core/llm_client.h"
#include "net/net.h"

typedef struct {
    WindowPtr     win;
    TEHandle      history_te;
    TEHandle      input_te;
    ControlHandle vscroll;
    ControlHandle btn_send;
    ControlHandle btn_clear;
    ControlHandle btn_settings;
    ControlHandle btn_image;
    ControlHandle popup_thinking;
    Rect          status_rect;
    Rect          history_frame;
    Rect          input_frame;
    char          status_text[160];
    llm_image_t   attached_img;
    bool          has_attached_img;
    bool          tsm_enabled;
    long          tsm_doc;      /* TSMDocumentID stored as opaque long */
    bool          drag_enabled;
    bool          drag_hilited;
    void         *drag_track_upp;
    void         *drag_recv_upp;
    const llm_config_t *cfg_ref;
    short         chat_font;
    short         chat_size;
    bool          history_focused;
    bool          busy;
} ui_chat_t;

bool ui_chat_create(ui_chat_t *ui, const llm_config_t *cfg);
void ui_chat_destroy(ui_chat_t *ui);

void ui_chat_set_status(ui_chat_t *ui, const llm_config_t *cfg, const char *state_msg);
void ui_chat_append_utf8(ui_chat_t *ui, const char *prefix_ascii, const char *utf8_text);
void ui_chat_clear(ui_chat_t *ui, llm_session_t *sess);

void ui_chat_update(ui_chat_t *ui);
void ui_chat_activate(ui_chat_t *ui, bool active);
void ui_chat_idle(ui_chat_t *ui);
void ui_chat_resize(ui_chat_t *ui, short width, short height);

void ui_chat_handle_click(ui_chat_t *ui, EventRecord *ev,
                          llm_config_t *cfg, llm_session_t *sess,
                          net_idle_fn idle_cb, void *idle_ctx);

void ui_chat_handle_key(ui_chat_t *ui, EventRecord *ev,
                        llm_config_t *cfg, llm_session_t *sess,
                        net_idle_fn idle_cb, void *idle_ctx);

void ui_chat_edit_command(ui_chat_t *ui, short menu_item);
void ui_chat_open_settings(ui_chat_t *ui, llm_config_t *cfg, llm_session_t *sess,
                           net_idle_fn idle_cb, void *idle_ctx);

#endif /* UI_CHAT_H */
