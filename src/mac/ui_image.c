/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "mac/ui_image.h"
#include "core/base64.h"

#include <Files.h>
#include <StandardFile.h>
#include <Gestalt.h>
#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <ImageCompression.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static void cstr_to_pstr(const char *src, Str255 dst) {
    size_t n = strlen(src);
    if (n > 255) n = 255;
    dst[0] = (unsigned char)n;
    if (n > 0) memcpy(dst + 1, src, n);
}

static void pstr_to_cstr(ConstStr255Param src, char *dst, size_t dst_cap) {
    if (!dst || dst_cap == 0) return;
    size_t n = src[0];
    if (n >= dst_cap) n = dst_cap - 1;
    if (n > 0) memcpy(dst, src + 1, n);
    dst[n] = '\0';
}

static OSType mime_to_mac_filetype(const char *mime) {
    if (!mime) return 'BINA';
    if (strcmp(mime, "image/jpeg") == 0) return 'JPEG';
    if (strcmp(mime, "image/png") == 0)  return 'PNGf';
    if (strcmp(mime, "image/gif") == 0)  return 'GIFf';
    if (strcmp(mime, "image/webp") == 0) return 'WEBP';
    return 'BINA';
}

bool ui_image_load_fsspec(const FSSpec *spec, llm_image_t *img_out,
                          char *err_out, size_t err_cap) {
    if (!spec || !img_out) return false;
    memset(img_out, 0, sizeof(*img_out));
    if (err_out && err_cap > 0) err_out[0] = '\0';

    short refNum = 0;
    OSErr err = FSpOpenDF(spec, fsRdPerm, &refNum);
    if (err != noErr) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Cannot open file (%d).", (int)err);
        return false;
    }

    long file_len = 0;
    err = GetEOF(refNum, &file_len);
    if (err != noErr || file_len <= 0) {
        FSClose(refNum);
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Empty or unreadable file.");
        return false;
    }
    if ((unsigned long)file_len > LLM_MAX_IMAGE_BYTES) {
        FSClose(refNum);
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "Image too large (max %u KB).",
                     (unsigned int)(LLM_MAX_IMAGE_BYTES / 1024u));
        }
        return false;
    }

    uint8_t *buf = (uint8_t *)malloc((size_t)file_len);
    if (!buf) {
        FSClose(refNum);
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Out of memory.");
        return false;
    }

    long to_read = file_len;
    err = FSRead(refNum, &to_read, buf);
    FSClose(refNum);

    if (err != noErr || to_read != file_len) {
        free(buf);
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Failed to read file (%d).", (int)err);
        return false;
    }

    const char *mime = image_detect_mime(buf, (size_t)file_len);
    if (!mime) {
        free(buf);
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "Unsupported image format (use JPEG, PNG, GIF, or WebP).");
        }
        return false;
    }

    img_out->bytes = buf;
    img_out->len = (size_t)file_len;
    strncpy(img_out->mime, mime, sizeof(img_out->mime) - 1);
    pstr_to_cstr(spec->name, img_out->filename, sizeof(img_out->filename));
    return true;
}

bool ui_image_pick_file(llm_image_t *img_out, char *err_out, size_t err_cap) {
    if (!img_out) return false;
    memset(img_out, 0, sizeof(*img_out));
    if (err_out && err_cap > 0) err_out[0] = '\0';

    StandardFileReply reply;
    StandardGetFile(NULL, -1, NULL, &reply);
    if (!reply.sfGood) {
        return false; /* User cancelled */
    }

    return ui_image_load_fsspec(&reply.sfFile, img_out, err_out, err_cap);
}

static void preview_with_quicktime(const FSSpec *spec) {
    long qt_ver = 0;
    if (Gestalt(gestaltQuickTime, &qt_ver) != noErr || qt_ver < 0x03000000L) {
        return; /* QuickTime 3+ Graphics Importer not available */
    }

    GraphicsImportComponent gi = NULL;
    if (GetGraphicsImporterForFile(spec, &gi) != noErr || !gi) {
        return;
    }

    Rect natural = { 0, 0, 240, 320 };
    GraphicsImportGetNaturalBounds(gi, &natural);

    short w = natural.right - natural.left;
    short h = natural.bottom - natural.top;
    if (w < 64) w = 64;
    if (h < 64) h = 64;
    if (w > 460) {
        h = (short)((long)h * 460L / w);
        w = 460;
    }
    if (h > 320) {
        w = (short)((long)w * 320L / h);
        h = 320;
    }

    Rect win_rect = { 60, 60, (short)(60 + h), (short)(60 + w) };
    WindowPtr win = NewCWindow(NULL, &win_rect, spec->name, true,
                               documentProc, (WindowPtr)-1L, true, 0);
    if (!win) {
        CloseComponent(gi);
        return;
    }

    Rect dest = { 0, 0, h, w };
    GraphicsImportSetGWorld(gi, (CGrafPtr)win, NULL);
    GraphicsImportSetBoundsRect(gi, &dest);

    GrafPtr save_port;
    GetPort(&save_port);
    SetPort(win);
    GraphicsImportDraw(gi);

    /* Simple preview loop until user clicks close box or presses any key */
    bool open = true;
    while (open) {
        EventRecord ev;
        if (WaitNextEvent(everyEvent, &ev, 10, NULL)) {
            if (ev.what == updateEvt && (WindowPtr)ev.message == win) {
                BeginUpdate(win);
                GraphicsImportDraw(gi);
                EndUpdate(win);
            } else if (ev.what == keyDown) {
                open = false;
            } else if (ev.what == mouseDown) {
                WindowPtr hit = NULL;
                short part = FindWindow(ev.where, &hit);
                if (hit == win && part == inGoAway && TrackGoAway(win, ev.where)) {
                    open = false;
                } else if (hit == win && part == inDrag) {
                    DragWindow(win, ev.where, &qd.screenBits.bounds);
                }
            }
        }
    }

    SetPort(save_port);
    DisposeWindow(win);
    CloseComponent(gi);
}

bool ui_image_save_and_preview(const llm_image_t *img,
                               char *saved_name_out, size_t saved_name_cap) {
    if (!img || !img->bytes || img->len == 0) return false;
    if (saved_name_out && saved_name_cap > 0) saved_name_out[0] = '\0';

    Str255 def_name;
    cstr_to_pstr(img->filename[0] ? img->filename : "llm_image.png", def_name);

    StandardFileReply reply;
    StandardPutFile("\pSave received image:", def_name, &reply);
    if (!reply.sfGood) {
        return false;
    }

    OSType ftype = mime_to_mac_filetype(img->mime);
    if (reply.sfReplacing) {
        FSpDelete(&reply.sfFile);
    }

    OSErr err = FSpCreate(&reply.sfFile, 'ogle', ftype, reply.sfScript);
    if (err != noErr) {
        return false;
    }

    short refNum = 0;
    err = FSpOpenDF(&reply.sfFile, fsWrPerm, &refNum);
    if (err != noErr) {
        return false;
    }

    long count = (long)img->len;
    err = FSWrite(refNum, &count, img->bytes);
    FSClose(refNum);
    if (err != noErr || count != (long)img->len) {
        return false;
    }

    if (saved_name_out && saved_name_cap > 0) {
        pstr_to_cstr(reply.sfFile.name, saved_name_out, saved_name_cap);
    }

    preview_with_quicktime(&reply.sfFile);
    return true;
}
