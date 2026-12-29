/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include <Quickdraw.h>
#include <Fonts.h>
#include <Windows.h>
#include <Menus.h>
#include <TextEdit.h>
#include <Dialogs.h>
#include <Events.h>
#include <Devices.h>
#include <ToolUtils.h>
#include <Gestalt.h>
#include <AppleEvents.h>
#include <TextServices.h>
#include <TSMTE.h>

#include <stdbool.h>
#include <string.h>

#include "core/llm_client.h"
#include "net/net.h"
#include "mac/prefs.h"
#include "mac/ui_chat.h"

enum {
    kMenuApple = 128,
    kMenuFile  = 129,
    kMenuEdit  = 130
};

static bool          g_running = true;
static bool          g_tsm_app = false;
static ui_chat_t     g_chat;
static llm_config_t  g_cfg;
static llm_session_t g_sess;

static void init_toolbox(void) {
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    FlushEvents(everyEvent, 0);

    /*
     * Enable TSM-aware mode only when TSMTE (inline TextEdit input) is present,
     * so Korean IME composes directly inside the chat input field.
     */
    g_tsm_app = false;
    long tsm_ver = 0, tsmte_attr = 0;
    if (Gestalt(gestaltTSMgrVersion, &tsm_ver) == noErr &&
        Gestalt(gestaltTSMTEAttr, &tsmte_attr) == noErr &&
        (tsmte_attr & (1L << gestaltTSMTEPresent)) != 0) {
        if (InitTSMAwareApplication() == noErr) {
            g_tsm_app = true;
        }
    }

    Handle mbar = GetNewMBar(128);
    if (mbar) {
        SetMenuBar(mbar);
        DisposeHandle(mbar);
        AppendResMenu(GetMenuHandle(kMenuApple), 'DRVR');
        DrawMenuBar();
    }
}

/*
 * Cooperative multitasking callback invoked during network I/O.
 * Keeps UI redraws alive and allows cancelling via Cmd+. (Command-Period).
 */
static bool app_net_idle(void *ctx) {
    (void)ctx;
    EventRecord ev;
    if (WaitNextEvent(updateMask | keyDownMask | app4Mask, &ev, 1, NULL)) {
        if (ev.what == updateEvt && (WindowPtr)ev.message == g_chat.win) {
            ui_chat_update(&g_chat);
        } else if (ev.what == keyDown) {
            char ch = (char)(ev.message & charCodeMask);
            if (((ev.modifiers & cmdKey) != 0 && ch == '.') || ch == 0x1B) {
                return false; /* Cancel request */
            }
        }
    }
    return true;
}

static void handle_menu_choice(long choice) {
    short menu_id = HiWord(choice);
    short item = LoWord(choice);
    if (menu_id == 0) return;

    switch (menu_id) {
        case kMenuApple:
            if (item == 1) {
                Alert(131, NULL);
            } else {
                Str255 da_name;
                GetMenuItemText(GetMenuHandle(kMenuApple), item, da_name);
                OpenDeskAcc(da_name);
            }
            break;

        case kMenuFile:
            switch (item) {
                case 1: /* Clear Chat */
                    ui_chat_clear(&g_chat, &g_sess);
                    ui_chat_set_status(&g_chat, &g_cfg, "Cleared");
                    break;
                case 2: /* Settings... */
                    ui_chat_open_settings(&g_chat, &g_cfg, &g_sess, app_net_idle, NULL);
                    break;
                case 4: /* Quit */
                    g_running = false;
                    break;
                default:
                    break;
            }
            break;

        case kMenuEdit:
            if (!SystemEdit(item - 1)) {
                ui_chat_edit_command(&g_chat, item);
            }
            break;

        default:
            break;
    }

    HiliteMenu(0);
}

int main(void) {
    init_toolbox();

    char net_err[128] = {0};
    net_init(net_err, sizeof(net_err));

    prefs_load(&g_cfg);
    llm_session_init(&g_sess);

    if (!ui_chat_create(&g_chat, &g_cfg)) {
        net_shutdown();
        if (g_tsm_app) CloseTSMAwareApplication();
        return 1;
    }

    if (net_get_backend() == NET_BACKEND_NONE && net_err[0] != '\0') {
        ui_chat_append_utf8(&g_chat, "[Network Warning] ", net_err);
    }

    while (g_running) {
        EventRecord ev;
        Boolean got = WaitNextEvent(everyEvent, &ev, 10, NULL);

        if (got && g_tsm_app) {
            if (TSMEvent(&ev)) {
                continue; /* Handled by Korean / international IME */
            }
        }

        if (!got) {
            ui_chat_idle(&g_chat);
            continue;
        }

        switch (ev.what) {
            case mouseDown: {
                WindowPtr hit_win = NULL;
                short part = FindWindow(ev.where, &hit_win);
                switch (part) {
                    case inMenuBar:
                        handle_menu_choice(MenuSelect(ev.where));
                        break;
                    case inSysWindow:
                        SystemClick(&ev, hit_win);
                        break;
                    case inDrag:
                        if (hit_win == g_chat.win) {
                            DragWindow(hit_win, ev.where, &qd.screenBits.bounds);
                        }
                        break;
                    case inGoAway:
                        if (hit_win == g_chat.win && TrackGoAway(hit_win, ev.where)) {
                            g_running = false;
                        }
                        break;
                    case inGrow:
                        if (hit_win == g_chat.win) {
                            Rect limits = { 220, 440, 1200, 1600 };
                            long sz = GrowWindow(hit_win, ev.where, &limits);
                            if (sz != 0) {
                                ui_chat_resize(&g_chat, LoWord(sz), HiWord(sz));
                            }
                        }
                        break;
                    case inContent:
                        if (hit_win != FrontWindow()) {
                            SelectWindow(hit_win);
                        } else if (hit_win == g_chat.win) {
                            ui_chat_handle_click(&g_chat, &ev, &g_cfg, &g_sess,
                                                 app_net_idle, NULL);
                        }
                        break;
                    default:
                        break;
                }
                break;
            }

            case keyDown:
            case autoKey: {
                char ch = (char)(ev.message & charCodeMask);
                if ((ev.modifiers & cmdKey) != 0) {
                    if (ev.what == keyDown) {
                        handle_menu_choice(MenuKey(ch));
                    }
                } else {
                    ui_chat_handle_key(&g_chat, &ev, &g_cfg, &g_sess,
                                       app_net_idle, NULL);
                }
                break;
            }

            case updateEvt:
                if ((WindowPtr)ev.message == g_chat.win) {
                    ui_chat_update(&g_chat);
                }
                break;

            case activateEvt:
                if ((WindowPtr)ev.message == g_chat.win) {
                    ui_chat_activate(&g_chat, (ev.modifiers & activeFlag) != 0);
                }
                break;

            case osEvt:
                if (((ev.message >> 24) & 0xFF) == suspendResumeMessage) {
                    ui_chat_activate(&g_chat, (ev.message & resumeFlag) != 0);
                }
                break;

            case kHighLevelEvent:
                AEProcessAppleEvent(&ev);
                break;

            default:
                break;
        }
    }

    llm_session_clear(&g_sess);
    ui_chat_destroy(&g_chat);
    net_shutdown();
    if (g_tsm_app) {
        CloseTSMAwareApplication();
    }
    return 0;
}
