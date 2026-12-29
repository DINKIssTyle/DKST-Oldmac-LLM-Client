/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef BASE64_H
#define BASE64_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/* Returns required output size (including NUL terminator) for base64_encode. */
size_t base64_encoded_size(size_t input_len);

/* Encodes raw bytes to NUL-terminated Base64 string. Returns length (excluding NUL). */
size_t base64_encode(const uint8_t *in, size_t in_len, char *out, size_t out_cap);

/*
 * Decodes Base64 string (ignoring ASCII whitespace) into raw bytes.
 * Returns number of decoded bytes written, or 0 on error.
 */
size_t base64_decode(const char *in, size_t in_len, uint8_t *out, size_t out_cap);

/*
 * Detects MIME type from image magic bytes:
 *   "image/jpeg", "image/png", "image/gif", "image/webp"
 * Returns NULL if unrecognized.
 */
const char *image_detect_mime(const uint8_t *data, size_t len);

/* Returns default file extension ("jpg", "png", "gif", "webp", or "bin") for MIME type. */
const char *image_mime_to_ext(const char *mime);

#endif /* BASE64_H */
