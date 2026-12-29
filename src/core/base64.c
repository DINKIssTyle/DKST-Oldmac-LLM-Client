/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "core/base64.h"

#include <string.h>

static const char k_b64_chars[65] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static int b64_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

size_t base64_encoded_size(size_t input_len) {
    return ((input_len + 2u) / 3u) * 4u + 1u;
}

size_t base64_encode(const uint8_t *in, size_t in_len, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    size_t needed = base64_encoded_size(in_len);
    if (out_cap < needed) {
        out[0] = '\0';
        return 0;
    }

    size_t i = 0;
    size_t w = 0;
    while (i + 3 <= in_len) {
        uint32_t v = ((uint32_t)in[i] << 16) |
                     ((uint32_t)in[i + 1] << 8) |
                     (uint32_t)in[i + 2];
        out[w++] = k_b64_chars[(v >> 18) & 0x3Fu];
        out[w++] = k_b64_chars[(v >> 12) & 0x3Fu];
        out[w++] = k_b64_chars[(v >> 6)  & 0x3Fu];
        out[w++] = k_b64_chars[v & 0x3Fu];
        i += 3;
    }

    size_t rem = in_len - i;
    if (rem == 1) {
        uint32_t v = (uint32_t)in[i] << 16;
        out[w++] = k_b64_chars[(v >> 18) & 0x3Fu];
        out[w++] = k_b64_chars[(v >> 12) & 0x3Fu];
        out[w++] = '=';
        out[w++] = '=';
    } else if (rem == 2) {
        uint32_t v = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8);
        out[w++] = k_b64_chars[(v >> 18) & 0x3Fu];
        out[w++] = k_b64_chars[(v >> 12) & 0x3Fu];
        out[w++] = k_b64_chars[(v >> 6)  & 0x3Fu];
        out[w++] = '=';
    }

    out[w] = '\0';
    return w;
}

size_t base64_decode(const char *in, size_t in_len, uint8_t *out, size_t out_cap) {
    if (!in || !out || out_cap == 0) return 0;

    uint32_t buf = 0;
    int bits = 0;
    size_t w = 0;

    for (size_t i = 0; i < in_len; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            continue;
        }
        if (c == '=') {
            break;
        }
        int v = b64_val(c);
        if (v < 0) {
            break;
        }
        buf = (buf << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (w >= out_cap) {
                return 0;
            }
            out[w++] = (uint8_t)((buf >> bits) & 0xFFu);
        }
    }
    return w;
}

const char *image_detect_mime(const uint8_t *data, size_t len) {
    if (!data || len < 4) return NULL;
    /* JPEG: FF D8 FF */
    if (data[0] == 0xFFu && data[1] == 0xD8u && data[2] == 0xFFu) {
        return "image/jpeg";
    }
    /* PNG: 89 50 4E 47 0D 0A 1A 0A */
    if (len >= 8 && data[0] == 0x89u && data[1] == 0x50u &&
        data[2] == 0x4Eu && data[3] == 0x47u) {
        return "image/png";
    }
    /* GIF: GIF87a / GIF89a */
    if (len >= 6 && data[0] == 'G' && data[1] == 'I' &&
        data[2] == 'F' && data[3] == '8') {
        return "image/gif";
    }
    /* WebP: RIFF....WEBP */
    if (len >= 12 && data[0] == 'R' && data[1] == 'I' &&
        data[2] == 'F' && data[3] == 'F' &&
        data[8] == 'W' && data[9] == 'E' &&
        data[10] == 'B' && data[11] == 'P') {
        return "image/webp";
    }
    return NULL;
}

const char *image_mime_to_ext(const char *mime) {
    if (!mime) return "bin";
    if (strcmp(mime, "image/jpeg") == 0) return "jpg";
    if (strcmp(mime, "image/png") == 0)  return "png";
    if (strcmp(mime, "image/gif") == 0)  return "gif";
    if (strcmp(mime, "image/webp") == 0) return "webp";
    return "bin";
}
