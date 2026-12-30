/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "Types.r"
#include "Menus.r"
#include "Windows.r"
#include "Dialogs.r"
#include "Controls.r"
#include "Processes.r"
#include "icons.r"

resource 'SIZE' (-1) {
    reserved,
    acceptSuspendResumeEvents,
    reserved,
    canBackground,
    multiFinderAware,
    backgroundAndForeground,
    dontGetFrontClicks,
    ignoreChildDiedEvents,
    is32BitCompatible,
    isHighLevelEventAware,
    onlyLocalHLEvents,
    notStationeryAware,
    dontUseTextEditServices,
    reserved,
    reserved,
    reserved,
    3072 * 1024,    /* Preferred size: 3 MB */
    1536 * 1024     /* Minimum size: 1.5 MB */
};

resource 'MBAR' (128, preload) {
    { 128, 129, 130 }
};

resource 'MENU' (128, preload) {
    128, textMenuProc,
    0x7FFFFFFD, enabled, apple,
    {
        "About DKST LLM Chat for Macintosh...", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain
    }
};

resource 'MENU' (129, preload) {
    129, textMenuProc,
    0x7FFFFFFB, enabled, "File",
    {
        "Clear Chat", noIcon, "K", noMark, plain,
        "Settings...", noIcon, ",", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Quit", noIcon, "Q", noMark, plain
    }
};

resource 'MENU' (130, preload) {
    130, textMenuProc,
    0x7FFFFFBD, enabled, "Edit",
    {
        "Undo", noIcon, "Z", noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Cut", noIcon, "X", noMark, plain,
        "Copy", noIcon, "C", noMark, plain,
        "Paste", noIcon, "V", noMark, plain,
        "Clear", noIcon, noKey, noMark, plain,
        "-", noIcon, noKey, noMark, plain,
        "Select All", noIcon, "A", noMark, plain
    }
};

/* Popup Menu: Endpoint */
resource 'MENU' (200, preload) {
    200, textMenuProc,
    allEnabled, enabled, "Endpoint",
    {
        "OpenAI", noIcon, noKey, noMark, plain,
        "oMLX", noIcon, noKey, noMark, plain,
        "LM Studio", noIcon, noKey, noMark, plain,
        "Anthropic", noIcon, noKey, noMark, plain
    }
};

/* Popup Menu: Model (populated dynamically via Fetch) */
resource 'MENU' (201, preload) {
    201, textMenuProc,
    allEnabled, enabled, "Model",
    {
        "(Fetch Models)", noIcon, noKey, noMark, plain
    }
};

/* Popup Menu: Thinking Effort (in main chat window left of Send) */
resource 'MENU' (202, preload) {
    202, textMenuProc,
    allEnabled, enabled, "Thinking",
    {
        "Think: Auto", noIcon, noKey, noMark, plain,
        "Think: Off", noIcon, noKey, noMark, plain,
        "Think: Low", noIcon, noKey, noMark, plain,
        "Think: Med", noIcon, noKey, noMark, plain,
        "Think: High", noIcon, noKey, noMark, plain
    }
};

/* Popup Menu: Font Family (populated dynamically via AppendResMenu 'FONT') */
resource 'MENU' (203, preload) {
    203, textMenuProc,
    allEnabled, enabled, "Font",
    {
        "(Default)", noIcon, noKey, noMark, plain
    }
};

/* Popup Menu: Font Size */
resource 'MENU' (204, preload) {
    204, textMenuProc,
    allEnabled, enabled, "Size",
    {
        "9", noIcon, noKey, noMark, plain,
        "10", noIcon, noKey, noMark, plain,
        "12", noIcon, noKey, noMark, plain,
        "14", noIcon, noKey, noMark, plain,
        "18", noIcon, noKey, noMark, plain
    }
};

/* Popup Controls for Settings Dialog (CDEF 63 = popupMenuProc) */
resource 'CNTL' (200, preload) {
    { 14, 118, 34, 340 },
    0,          /* title width */
    visible,
    0,          /* title justification */
    200,        /* MENU ID */
    1008,       /* popupMenuProc (63 * 16) */
    0,
    ""
};

resource 'CNTL' (201, preload) {
    { 110, 118, 130, 320 },
    0,
    visible,
    0,
    201,        /* MENU ID */
    1008,       /* popupMenuProc */
    0,
    ""
};

/* Thinking Effort Popup Control for Main Chat Window */
resource 'CNTL' (202, preload) {
    { 314, 274, 334, 382 },
    0,
    visible,
    0,
    202,        /* MENU ID */
    1008,       /* popupMenuProc */
    0,
    ""
};

/* Font & Size Popup Controls for Settings Dialog */
resource 'CNTL' (203, preload) {
    { 278, 118, 298, 286 },
    0,
    visible,
    0,
    203,        /* MENU ID */
    1008,       /* popupMenuProc */
    0,
    ""
};

resource 'CNTL' (204, preload) {
    { 278, 336, 298, 398 },
    0,
    visible,
    0,
    204,        /* MENU ID */
    1008,       /* popupMenuProc */
    0,
    ""
};

/* Main Chat Window */
resource 'WIND' (128, preload) {
    { 48, 24, 388, 504 },
    documentProc,
    visible,
    goAway,
    0x0,
    "DKST LLM Chat for Macintosh",
    centerMainScreen
};

/* Settings Dialog */
resource 'DLOG' (129, preload) {
    { 40, 56, 390, 468 },
    dBoxProc,
    invisible,
    noGoAway,
    0x0,
    129,
    "Settings",
    centerMainScreen
};

resource 'DITL' (129, preload) {
    {
        /* 1: OK */
        { 316, 330, 336, 398 }, Button { enabled, "OK" },
        /* 2: Cancel */
        { 316, 250, 336, 318 }, Button { enabled, "Cancel" },

        /* 3-4: Endpoint */
        { 16, 12, 32, 112 }, StaticText { disabled, "Endpoint:" },
        { 14, 118, 34, 340 }, Control { enabled, 200 },

        /* 5-6: Host:Port */
        { 46, 12, 62, 112 }, StaticText { disabled, "Host:Port:" },
        { 46, 118, 62, 396 }, EditText { enabled, "127.0.0.1:1234" },

        /* 7-8: API Key */
        { 78, 12, 94, 112 }, StaticText { disabled, "API Key:" },
        { 78, 118, 94, 396 }, EditText { enabled, "" },

        /* 9-11: Model + Fetch */
        { 112, 12, 128, 112 }, StaticText { disabled, "Model:" },
        { 110, 118, 130, 320 }, Control { enabled, 201 },
        { 110, 328, 130, 398 }, Button { enabled, "Fetch" },

        /* 12-13: System Prompt */
        { 144, 12, 160, 112 }, StaticText { disabled, "System Prompt:" },
        { 144, 118, 184, 396 }, EditText { enabled, "" },

        /* 14-15: Temperature */
        { 198, 12, 214, 184 }, StaticText { disabled, "Temperature (blank=auto):" },
        { 198, 192, 214, 260 }, EditText { enabled, "" },

        /* 16-19: Max History + 2 Checkboxes */
        { 226, 12, 242, 150 }, StaticText { disabled, "Max History (turns):" },
        { 226, 156, 242, 210 }, EditText { enabled, "10" },
        { 252, 16, 270, 160 }, CheckBox { enabled, "No History" },
        { 252, 170, 270, 398 }, CheckBox { enabled, "Follow Server (Stateful)" },

        /* 20-23: Font & Size */
        { 280, 12, 296, 112 }, StaticText { disabled, "Chat Font:" },
        { 278, 118, 298, 286 }, Control { enabled, 203 },
        { 280, 294, 296, 332 }, StaticText { disabled, "Size:" },
        { 278, 336, 298, 398 }, Control { enabled, 204 },

        /* 24: Streaming Checkbox */
        { 316, 16, 334, 236 }, CheckBox { enabled, "Streaming (Real-time)" }
    }
};

/* Error / Info Alert */
resource 'ALRT' (130, preload) {
    { 100, 100, 220, 440 },
    130,
    {
        OK, visible, sound1,
        OK, visible, sound1,
        OK, visible, sound1,
        OK, visible, sound1
    },
    alertPositionMainScreen
};

resource 'DITL' (130, preload) {
    {
        { 86, 256, 106, 324 }, Button { enabled, "OK" },
        { 14, 64, 76, 324 }, StaticText { disabled, "^0" }
    }
};

/* About Alert */
resource 'ALRT' (131, preload) {
    { 100, 100, 230, 470 },
    131,
    {
        OK, visible, silent,
        OK, visible, silent,
        OK, visible, silent,
        OK, visible, silent
    },
    alertPositionMainScreen
};

resource 'DITL' (131, preload) {
    {
        { 96, 286, 116, 354 }, Button { enabled, "OK" },
        { 14, 62, 84, 356 }, StaticText {
            disabled,
            "DKST LLM Chat for Macintosh (68k/PPC)\r"
            "OpenAI / oMLX / LM Studio / Anthropic\r"
            "Created by DINKIssTyle on 2026.\r"
            "Copyright (C) 2026 DINKI'ssTyle."
        },
        { 16, 16, 48, 48 }, Icon { disabled, 128 }
    }
};
