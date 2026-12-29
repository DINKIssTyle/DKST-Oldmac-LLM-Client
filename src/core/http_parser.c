/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "core/http_parser.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static int ascii_strncasecmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i];
        unsigned char cb = (unsigned char)b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return (int)ca - (int)cb;
        if (ca == '\0') return 0;
    }
    return 0;
}

static bool header_contains_chunked(const char *headers, size_t headers_len) {
    const char *p = headers;
    const char *end = headers + headers_len;
    while (p < end) {
        const char *line_end = p;
        while (line_end < end && *line_end != '\r' && *line_end != '\n') {
            line_end++;
        }
        size_t line_len = (size_t)(line_end - p);
        if (line_len >= 18 && ascii_strncasecmp(p, "transfer-encoding:", 18) == 0) {
            const char *v = p + 18;
            while (v < line_end) {
                if ((size_t)(line_end - v) >= 7 &&
                    ascii_strncasecmp(v, "chunked", 7) == 0) {
                    return true;
                }
                v++;
            }
        }
        p = line_end;
        while (p < end && (*p == '\r' || *p == '\n')) {
            p++;
        }
    }
    return false;
}

bool http_parse_host_port(const char *input,
                          char *host_out, size_t host_cap,
                          uint16_t *port_out) {
    if (!input || !host_out || host_cap == 0 || !port_out) {
        return false;
    }
    host_out[0] = '\0';
    *port_out = 80;

    const char *p = input;
    while (*p == ' ' || *p == '\t') p++;

    /* Strip optional http:// or https:// */
    if (ascii_strncasecmp(p, "http://", 7) == 0) {
        p += 7;
    } else if (ascii_strncasecmp(p, "https://", 8) == 0) {
        p += 8;
    }

    /* Stop at '/', whitespace, or NUL */
    const char *end = p;
    while (*end && *end != '/' && *end != ' ' && *end != '\t' &&
           *end != '\r' && *end != '\n') {
        end++;
    }
    if (end == p) {
        return false;
    }

    /* Find last ':' for port */
    const char *colon = NULL;
    for (const char *q = p; q < end; q++) {
        if (*q == ':') {
            colon = q;
        }
    }

    const char *host_end = colon ? colon : end;
    size_t host_len = (size_t)(host_end - p);
    if (host_len == 0 || host_len >= host_cap) {
        return false;
    }
    memcpy(host_out, p, host_len);
    host_out[host_len] = '\0';

    if (colon) {
        const char *pp = colon + 1;
        if (pp == end) {
            return false;
        }
        unsigned long port = 0;
        while (pp < end) {
            if (!isdigit((unsigned char)*pp)) {
                return false;
            }
            port = port * 10ul + (unsigned long)(*pp - '0');
            if (port > 65535ul) {
                return false;
            }
            pp++;
        }
        if (port == 0) {
            return false;
        }
        *port_out = (uint16_t)port;
    }

    return true;
}

static bool decode_chunked(const char *src, size_t src_len,
                           char **out_buf, size_t *out_len) {
    char *dst = (char *)malloc(src_len + 1);
    if (!dst) {
        return false;
    }
    size_t w = 0;
    size_t pos = 0;

    while (pos < src_len) {
        /* Skip leading whitespace/CRLF if any */
        while (pos < src_len && (src[pos] == '\r' || src[pos] == '\n' || src[pos] == ' ')) {
            pos++;
        }
        if (pos >= src_len) break;

        /* Parse hex chunk size */
        size_t chunk_size = 0;
        bool has_hex = false;
        while (pos < src_len) {
            char c = src[pos];
            if (c >= '0' && c <= '9') {
                chunk_size = (chunk_size << 4) | (size_t)(c - '0');
                has_hex = true;
                pos++;
            } else if (c >= 'a' && c <= 'f') {
                chunk_size = (chunk_size << 4) | (size_t)(c - 'a' + 10);
                has_hex = true;
                pos++;
            } else if (c >= 'A' && c <= 'F') {
                chunk_size = (chunk_size << 4) | (size_t)(c - 'A' + 10);
                has_hex = true;
                pos++;
            } else {
                break;
            }
        }
        if (!has_hex) {
            free(dst);
            return false;
        }

        /* Skip optional chunk extensions until CRLF/LF */
        while (pos < src_len && src[pos] != '\n') {
            pos++;
        }
        if (pos < src_len && src[pos] == '\n') {
            pos++;
        }

        if (chunk_size == 0) {
            break;
        }
        if (pos + chunk_size > src_len) {
            chunk_size = src_len - pos;
        }
        memcpy(dst + w, src + pos, chunk_size);
        w += chunk_size;
        pos += chunk_size;
    }

    dst[w] = '\0';
    *out_buf = dst;
    *out_len = w;
    return true;
}

bool http_parse_response(const char *raw, size_t raw_len, http_response_t *resp) {
    if (!raw || raw_len < 12 || !resp) {
        return false;
    }
    resp->status_code = 0;
    resp->body = NULL;
    resp->body_len = 0;

    /* Find header/body separator (\r\n\r\n or \n\n) */
    size_t hdr_end = 0;
    size_t body_start = 0;
    for (size_t i = 0; i + 3 < raw_len; i++) {
        if (raw[i] == '\r' && raw[i + 1] == '\n' &&
            raw[i + 2] == '\r' && raw[i + 3] == '\n') {
            hdr_end = i;
            body_start = i + 4;
            break;
        }
    }
    if (body_start == 0) {
        for (size_t i = 0; i + 1 < raw_len; i++) {
            if (raw[i] == '\n' && raw[i + 1] == '\n') {
                hdr_end = i;
                body_start = i + 2;
                break;
            }
        }
    }
    if (body_start == 0) {
        return false;
    }

    /* Parse status line: HTTP/1.x NNN ... */
    const char *sp = memchr(raw, ' ', hdr_end);
    if (!sp || (size_t)(sp - raw) + 4 > hdr_end) {
        return false;
    }
    while (sp < raw + hdr_end && *sp == ' ') sp++;
    if (!isdigit((unsigned char)sp[0]) ||
        !isdigit((unsigned char)sp[1]) ||
        !isdigit((unsigned char)sp[2])) {
        return false;
    }
    resp->status_code = (sp[0] - '0') * 100 + (sp[1] - '0') * 10 + (sp[2] - '0');

    const char *body_ptr = raw + body_start;
    size_t body_raw_len = raw_len - body_start;

    if (header_contains_chunked(raw, hdr_end)) {
        return decode_chunked(body_ptr, body_raw_len, &resp->body, &resp->body_len);
    }

    resp->body = (char *)malloc(body_raw_len + 1);
    if (!resp->body) {
        return false;
    }
    if (body_raw_len > 0) {
        memcpy(resp->body, body_ptr, body_raw_len);
    }
    resp->body[body_raw_len] = '\0';
    resp->body_len = body_raw_len;
    return true;
}

void http_response_free(http_response_t *resp) {
    if (!resp) return;
    free(resp->body);
    resp->body = NULL;
    resp->body_len = 0;
    resp->status_code = 0;
}
