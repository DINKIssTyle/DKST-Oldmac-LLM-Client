/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "core/json_lite.h"
#include "core/korean_codec.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

/* ---------------- Growable Buffer ---------------- */

void jbuf_init(jbuf_t *b, size_t initial_cap) {
    if (initial_cap < 64) {
        initial_cap = 64;
    }
    b->data = (char *)malloc(initial_cap);
    b->len = 0;
    b->cap = b->data ? initial_cap : 0;
    b->oom = (b->data == NULL);
    if (b->data) {
        b->data[0] = '\0';
    }
}

void jbuf_free(jbuf_t *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    b->oom = false;
}

static bool jbuf_reserve(jbuf_t *b, size_t add) {
    if (b->oom) {
        return false;
    }
    size_t needed = b->len + add + 1;
    if (needed <= b->cap) {
        return true;
    }
    size_t new_cap = b->cap ? b->cap : 64;
    while (new_cap < needed) {
        new_cap *= 2;
    }
    char *p = (char *)realloc(b->data, new_cap);
    if (!p) {
        b->oom = true;
        return false;
    }
    b->data = p;
    b->cap = new_cap;
    return true;
}

bool jbuf_append_mem(jbuf_t *b, const char *s, size_t n) {
    if (!jbuf_reserve(b, n)) {
        return false;
    }
    if (n > 0) {
        memcpy(b->data + b->len, s, n);
        b->len += n;
    }
    b->data[b->len] = '\0';
    return true;
}

bool jbuf_append_str(jbuf_t *b, const char *s) {
    return jbuf_append_mem(b, s, strlen(s));
}

bool jbuf_append_char(jbuf_t *b, char c) {
    return jbuf_append_mem(b, &c, 1);
}

bool jbuf_append_int(jbuf_t *b, long v) {
    char tmp[32];
    int n = snprintf(tmp, sizeof(tmp), "%ld", v);
    if (n < 0) {
        return false;
    }
    return jbuf_append_mem(b, tmp, (size_t)n);
}

bool jbuf_append_json_string(jbuf_t *b, const char *s) {
    if (!jbuf_append_char(b, '"')) {
        return false;
    }
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char c = *p;
        switch (c) {
            case '"':  if (!jbuf_append_str(b, "\\\"")) return false; break;
            case '\\': if (!jbuf_append_str(b, "\\\\")) return false; break;
            case '\b': if (!jbuf_append_str(b, "\\b"))  return false; break;
            case '\f': if (!jbuf_append_str(b, "\\f"))  return false; break;
            case '\n': if (!jbuf_append_str(b, "\\n"))  return false; break;
            case '\r': if (!jbuf_append_str(b, "\\r"))  return false; break;
            case '\t': if (!jbuf_append_str(b, "\\t"))  return false; break;
            default:
                if (c < 0x20u) {
                    char esc[8];
                    snprintf(esc, sizeof(esc), "\\u%04x", (unsigned int)c);
                    if (!jbuf_append_str(b, esc)) return false;
                } else {
                    if (!jbuf_append_char(b, (char)c)) return false;
                }
                break;
        }
    }
    return jbuf_append_char(b, '"');
}

/* ---------------- Lightweight JSON Scanner ---------------- */

static const char *skip_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_hex4(const char *p, uint32_t *out) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        int h = hex_val(p[i]);
        if (h < 0) return false;
        v = (v << 4) | (uint32_t)h;
    }
    *out = v;
    return true;
}

/*
 * Parses a JSON string starting at *pp (which must point to '"').
 * Advances *pp to the character immediately after the closing '"'.
 * Writes unescaped UTF-8 into out[0..out_cap-1] if out != NULL.
 */
static bool parse_string(const char **pp, char *out, size_t out_cap) {
    const char *p = *pp;
    if (*p != '"') {
        return false;
    }
    p++;

    size_t w = 0;
    size_t max_w = (out && out_cap > 0) ? (out_cap - 1) : 0;

    while (*p && *p != '"') {
        if (*p == '\\') {
            p++;
            if (!*p) return false;
            char esc = *p++;
            char ch = 0;
            bool has_char = true;
            switch (esc) {
                case '"':  ch = '"';  break;
                case '\\': ch = '\\'; break;
                case '/':  ch = '/';  break;
                case 'b':  ch = '\b'; break;
                case 'f':  ch = '\f'; break;
                case 'n':  ch = '\n'; break;
                case 'r':  ch = '\r'; break;
                case 't':  ch = '\t'; break;
                case 'u': {
                    has_char = false;
                    uint32_t cp = 0;
                    if (!parse_hex4(p, &cp)) return false;
                    p += 4;
                    /* Handle UTF-16 surrogate pair */
                    if (cp >= 0xD800u && cp <= 0xDBFFu && p[0] == '\\' && p[1] == 'u') {
                        uint32_t low = 0;
                        if (parse_hex4(p + 2, &low) && low >= 0xDC00u && low <= 0xDFFFu) {
                            p += 6;
                            cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                        }
                    }
                    if (out) {
                        char u8[4];
                        size_t n = utf8_encode_codepoint(cp, u8);
                        if (w + n <= max_w) {
                            memcpy(out + w, u8, n);
                            w += n;
                        }
                    }
                    break;
                }
                default:
                    ch = esc;
                    break;
            }
            if (has_char && out && w < max_w) {
                out[w++] = ch;
            }
        } else {
            if (out && w < max_w) {
                out[w++] = *p;
            }
            p++;
        }
    }

    if (*p != '"') {
        return false;
    }
    p++;
    if (out && out_cap > 0) {
        out[w] = '\0';
    }
    *pp = p;
    return true;
}

/* Skips any single JSON value (string, object, array, number, bool, null). */
static const char *skip_value(const char *p) {
    p = skip_ws(p);
    if (!*p) return p;

    if (*p == '"') {
        const char *q = p;
        if (parse_string(&q, NULL, 0)) {
            return q;
        }
        return p + strlen(p);
    }
    if (*p == '{' || *p == '[') {
        char open = *p;
        char close = (open == '{') ? '}' : ']';
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                const char *q = p;
                if (!parse_string(&q, NULL, 0)) return p + strlen(p);
                p = q;
                continue;
            }
            if (*p == open) {
                depth++;
            } else if (*p == close) {
                depth--;
                if (depth == 0) {
                    return p + 1;
                }
            }
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') {
        p++;
    }
    return p;
}

/*
 * Finds a direct key inside a JSON object starting at obj_start ('{').
 * Returns pointer to the value of that key, or NULL if not found.
 */
static const char *find_object_key(const char *obj_start, const char *target_key) {
    const char *p = skip_ws(obj_start);
    if (*p != '{') {
        return NULL;
    }
    p++;

    char key_buf[128];
    while (*p) {
        p = skip_ws(p);
        if (*p == '}') {
            return NULL;
        }
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"') {
            return NULL;
        }
        if (!parse_string(&p, key_buf, sizeof(key_buf))) {
            return NULL;
        }
        p = skip_ws(p);
        if (*p != ':') {
            return NULL;
        }
        p = skip_ws(p + 1);
        if (strcmp(key_buf, target_key) == 0) {
            return p;
        }
        p = skip_value(p);
    }
    return NULL;
}

/*
 * Returns pointer to element at index 'idx' inside a JSON array starting at arr_start ('[').
 */
static const char *array_element_at(const char *arr_start, size_t idx) {
    const char *p = skip_ws(arr_start);
    if (*p != '[') {
        return NULL;
    }
    p++;

    size_t cur = 0;
    while (*p) {
        p = skip_ws(p);
        if (*p == ']') {
            return NULL;
        }
        if (*p == ',') {
            p++;
            continue;
        }
        if (cur == idx) {
            return p;
        }
        p = skip_value(p);
        cur++;
    }
    return NULL;
}

/* ---------------- Public Extractors ---------------- */

bool json_extract_openai_content(const char *json, char *out, size_t out_cap) {
    if (!json || !out || out_cap == 0) return false;
    out[0] = '\0';

    const char *choices = find_object_key(json, "choices");
    if (!choices) return false;

    const char *first = array_element_at(choices, 0);
    if (!first) return false;

    const char *message = find_object_key(first, "message");
    if (!message) return false;

    const char *content = find_object_key(message, "content");
    if (!content) return false;

    content = skip_ws(content);
    if (*content != '"') return false;
    return parse_string(&content, out, out_cap);
}

bool json_extract_lmstudio_chat(const char *json,
                                char *content_out, size_t content_cap,
                                char *response_id_out, size_t response_id_cap) {
    if (!json || !content_out || content_cap == 0) return false;
    content_out[0] = '\0';
    if (response_id_out && response_id_cap > 0) {
        response_id_out[0] = '\0';
    }

    /* Optional response_id at top level */
    if (response_id_out && response_id_cap > 0) {
        const char *rid = find_object_key(json, "response_id");
        if (rid) {
            rid = skip_ws(rid);
            if (*rid == '"') {
                parse_string(&rid, response_id_out, response_id_cap);
            }
        }
    }

    /* output[] array containing {"type": "message", "content": "..."} */
    const char *output = find_object_key(json, "output");
    if (!output) return false;

    size_t w = 0;
    size_t max_w = content_cap - 1;
    bool found_any = false;

    for (size_t i = 0; ; i++) {
        const char *item = array_element_at(output, i);
        if (!item) break;

        const char *type_val = find_object_key(item, "type");
        char type_str[32] = {0};
        if (type_val) {
            type_val = skip_ws(type_val);
            if (*type_val == '"') {
                parse_string(&type_val, type_str, sizeof(type_str));
            }
        }
        /* Accept items with type == "message" (or omitted type with content) */
        if (type_str[0] != '\0' && strcmp(type_str, "message") != 0) {
            continue;
        }

        const char *cval = find_object_key(item, "content");
        if (cval) {
            cval = skip_ws(cval);
            if (*cval == '"') {
                if (found_any && w < max_w) {
                    content_out[w++] = '\n';
                }
                if (parse_string(&cval, content_out + w, content_cap - w)) {
                    w += strlen(content_out + w);
                    found_any = true;
                }
            }
        }
    }

    content_out[w] = '\0';
    return found_any;
}

bool json_extract_anthropic_content(const char *json, char *out, size_t out_cap) {
    if (!json || !out || out_cap == 0) return false;
    out[0] = '\0';

    const char *content = find_object_key(json, "content");
    if (!content) return false;

    size_t w = 0;
    size_t max_w = out_cap - 1;
    bool found_any = false;

    for (size_t i = 0; ; i++) {
        const char *item = array_element_at(content, i);
        if (!item) break;

        const char *type_val = find_object_key(item, "type");
        char type_str[32] = {0};
        if (type_val) {
            type_val = skip_ws(type_val);
            if (*type_val == '"') {
                parse_string(&type_val, type_str, sizeof(type_str));
            }
        }
        if (type_str[0] != '\0' && strcmp(type_str, "text") != 0) {
            continue;
        }

        const char *text_val = find_object_key(item, "text");
        if (text_val) {
            text_val = skip_ws(text_val);
            if (*text_val == '"') {
                if (found_any && w < max_w) {
                    out[w++] = '\n';
                }
                if (parse_string(&text_val, out + w, out_cap - w)) {
                    w += strlen(out + w);
                    found_any = true;
                }
            }
        }
    }

    out[w] = '\0';
    return found_any;
}

size_t json_extract_models(const char *json,
                           char *models_buf, size_t max_models, size_t max_id_len) {
    if (!json || !models_buf || max_models == 0 || max_id_len == 0) return 0;

    const char *data = find_object_key(json, "data");
    if (!data) {
        /* Fallback for LM Studio /api/v1/models which may use "models" */
        data = find_object_key(json, "models");
        if (!data) return 0;
    }

    size_t count = 0;
    for (size_t i = 0; count < max_models; i++) {
        const char *item = array_element_at(data, i);
        if (!item) break;

        const char *id_val = find_object_key(item, "id");
        if (!id_val) {
            id_val = find_object_key(item, "key");
        }
        if (id_val) {
            id_val = skip_ws(id_val);
            if (*id_val == '"') {
                char *dst = models_buf + (count * max_id_len);
                if (parse_string(&id_val, dst, max_id_len) && dst[0] != '\0') {
                    count++;
                }
            }
        }
    }
    return count;
}

bool json_extract_error_message(const char *json, char *out, size_t out_cap) {
    if (!json || !out || out_cap == 0) return false;
    out[0] = '\0';

    const char *err = find_object_key(json, "error");
    if (!err) return false;
    err = skip_ws(err);

    if (*err == '"') {
        return parse_string(&err, out, out_cap);
    }
    if (*err == '{') {
        const char *msg = find_object_key(err, "message");
        if (msg) {
            msg = skip_ws(msg);
            if (*msg == '"') {
                return parse_string(&msg, out, out_cap);
            }
        }
    }
    return false;
}

bool json_extract_image_b64(const char *text,
                            char *mime_out, size_t mime_cap,
                            char **b64_out, size_t *b64_len_out) {
    if (!text || !b64_out || !b64_len_out) return false;
    *b64_out = NULL;
    *b64_len_out = 0;
    if (mime_out && mime_cap > 0) mime_out[0] = '\0';

    /* 1. Try standard /v1/images/generations: data[0].b64_json */
    const char *data = find_object_key(text, "data");
    if (data) {
        const char *first = array_element_at(data, 0);
        if (first) {
            const char *b64_val = find_object_key(first, "b64_json");
            if (b64_val) {
                b64_val = skip_ws(b64_val);
                if (*b64_val == '"') {
                    const char *start = b64_val + 1;
                    const char *end = start;
                    while (*end && *end != '"') {
                        if (*end == '\\' && end[1]) end += 2;
                        else end++;
                    }
                    size_t cap = (size_t)(end - start) + 1;
                    char *buf = (char *)malloc(cap);
                    if (!buf) return false;
                    const char *p = b64_val;
                    if (parse_string(&p, buf, cap) && buf[0] != '\0') {
                        *b64_out = buf;
                        *b64_len_out = strlen(buf);
                        if (mime_out && mime_cap > 0) {
                            strncpy(mime_out, "image/png", mime_cap - 1);
                            mime_out[mime_cap - 1] = '\0';
                        }
                        return true;
                    }
                    free(buf);
                }
            }
        }
    }

    /* 2. Search for embedded "data:image/<subtype>;base64,<payload>" */
    const char *uri = strstr(text, "data:image/");
    if (uri) {
        const char *semi = strstr(uri, ";base64,");
        if (semi && (size_t)(semi - uri) < 48) {
            if (mime_out && mime_cap > 0) {
                size_t mlen = (size_t)(semi - (uri + 5));
                if (mlen >= mime_cap) mlen = mime_cap - 1;
                memcpy(mime_out, uri + 5, mlen);
                mime_out[mlen] = '\0';
            }
            const char *p = semi + 8;
            const char *end = p;
            while (*end && *end != '"' && *end != ')' && *end != '\'' &&
                   *end != ' ' && *end != '\r' && *end != '\n' && *end != '\\') {
                end++;
            }
            size_t len = (size_t)(end - p);
            if (len >= 16) {
                char *buf = (char *)malloc(len + 1);
                if (!buf) return false;
                memcpy(buf, p, len);
                buf[len] = '\0';
                *b64_out = buf;
                *b64_len_out = len;
                return true;
            }
        }
    }

    return false;
}
