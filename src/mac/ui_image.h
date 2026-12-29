/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef UI_IMAGE_H
#define UI_IMAGE_H

#include <stddef.h>
#include <stdbool.h>
#include <Files.h>
#include "core/llm_client.h"

/*
 * Loads and validates a JPEG/PNG/GIF/WebP image from an existing FSSpec
 * (used by both StandardGetFile and Drag Manager drag-and-drop).
 */
bool ui_image_load_fsspec(const FSSpec *spec, llm_image_t *img_out,
                          char *err_out, size_t err_cap);

/*
 * Opens Classic Mac OS StandardGetFile dialog to pick a JPEG/PNG/GIF/WebP image.
 * Caller must free img_out via llm_image_free().
 */
bool ui_image_pick_file(llm_image_t *img_out, char *err_out, size_t err_cap);

/*
 * Opens StandardPutFile to save a received image with proper Classic Mac OS
 * File Type ('JPEG'/'PNGf'/'GIFf') and Creator ('ogle' PictureViewer), and
 * optionally previews it via QuickTime Graphics Importer if available.
 */
bool ui_image_save_and_preview(const llm_image_t *img,
                               char *saved_name_out, size_t saved_name_cap);

#endif /* UI_IMAGE_H */
