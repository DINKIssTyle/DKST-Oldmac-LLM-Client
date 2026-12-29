/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "core/sse_parser.h"
#include "core/korean_codec.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static int ascii_strncasecmp_s(const char *a, const char *b, size_t n) {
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

static bool headers_have_chunked(const char *hdr, size_t len) {
    const char *p = hdr;
    const char *end = hdr + len;
    while (p < end) {
        const char *le = p;
        while (le < end && *le != '\r' && *le != '\n') le++;
        if ((size_t)(le - p) >= 18 && ascii_strncasecmp_s(p, "transfer-encoding:", 18) == 0) {
            for (const char *v = p + 18; v + 7 <= le; v++) {
                if (ascii_strncasecmp_s(v, "chunked", 7) == 0) return true;
            }
        }
        p = le;
        while (p < end && (*p == '\r' || *p == '\n')) p++;
    }
    return false;
}

/* ---------------- Mini JSON helpers for SSE data payloads ---------------- */

static const char *skip_ws_s(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

static int hex4_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_hex4_s(const char *p, uint32_t *out) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        int h = hex4_digit(p[i]);
        if (h < 0) return false;
        v = (v << 4) | (uint32_t)h;
    }
    *out = v;
    return true;
}

static bool parse_json_str_s(const char **pp, char *out, size_t out_cap) {
    const char *p = *pp;
    if (*p != '"') return false;
    p++;
    size_t w = 0;
    size_t max_w = (out && out_cap > 0) ? (out_cap - 1) : 0;

    while (*p && *p != '"') {
        if (*p == '\\') {
            p++;
            if (!*p) return false;
            char esc = *p++;
            char ch = 0;
            bool emit = true;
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
                    emit = false;
                    uint32_t cp = 0;
                    if (!parse_hex4_s(p, &cp)) return false;
                    p += 4;
                    if (cp >= 0xD800u && cp <= 0xDBFFu && p[0] == '\\' && p[1] == 'u') {
                        uint32_t low = 0;
                        if (parse_hex4_s(p + 2, &low) && low >= 0xDC00u && low <= 0xDFFFu) {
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
                default: ch = esc; break;
            }
            if (emit && out && w < max_w) out[w++] = ch;
        } else {
            if (out && w < max_w) out[w++] = *p;
            p++;
        }
    }
    if (*p != '"') return false;
    p++;
    if (out && out_cap > 0) out[w] = '\0';
    *pp = p;
    return true;
}

static const char *skip_val_s(const char *p) {
    p = skip_ws_s(p);
    if (!*p) return p;
    if (*p == '"') {
        const char *q = p;
        return parse_json_str_s(&q, NULL, 0) ? q : p + strlen(p);
    }
    if (*p == '{' || *p == '[') {
        char open = *p, close = (open == '{') ? '}' : ']';
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                const char *q = p;
                if (!parse_json_str_s(&q, NULL, 0)) return p + strlen(p);
                p = q;
                continue;
            }
            if (*p == open) depth++;
            else if (*p == close && --depth == 0) return p + 1;
            p++;
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n') p++;
    return p;
}

static const char *find_key_s(const char *obj, const char *key) {
    const char *p = skip_ws_s(obj);
    if (*p != '{') return NULL;
    p++;
    char kbuf[64];
    while (*p) {
        p = skip_ws_s(p);
        if (*p == '}') return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        if (!parse_json_str_s(&p, kbuf, sizeof(kbuf))) return NULL;
        p = skip_ws_s(p);
        if (*p != ':') return NULL;
        p = skip_ws_s(p + 1);
        if (strcmp(kbuf, key) == 0) return p;
        p = skip_val_s(p);
    }
    return NULL;
}

static const char *arr_first_s(const char *arr) {
    const char *p = skip_ws_s(arr);
    if (*p != '[') return NULL;
    p = skip_ws_s(p + 1);
    return (*p == ']' || *p == '\0') ? NULL : p;
}

/* ---------------- SSE Line Dispatch ---------------- */

static void emit_delta(sse_parser_t *p, const char *delta) {
    size_t n = strlen(delta);
    if (n == 0) return;
    p->got_any_delta = true;
    jbuf_append_mem(&p->full_reply, delta, n);
    if (p->on_delta) {
        p->on_delta(delta, n, p->on_delta_ctx);
    }
}

static void notify_thinking(sse_parser_t *p) {
    if (p && p->on_thinking) {
        p->on_thinking(p->on_delta_ctx);
    }
}

static void handle_sse_data(sse_parser_t *p, const char *json) {
    json = skip_ws_s(json);
    if (*json == '\0' || strcmp(json, "[DONE]") == 0) {
        return;
    }

    char delta_buf[2048];
    delta_buf[0] = '\0';

    if (p->endpoint == LLM_EP_ANTHROPIC) {
        /* {"type":"content_block_delta","delta":{"type":"thinking_delta","thinking":"..."}}
         * {"type":"content_block_delta","delta":{"type":"text_delta","text":"..."}} */
        const char *delta = find_key_s(json, "delta");
        if (delta) {
            const char *thk = find_key_s(delta, "thinking");
            if (thk) {
                thk = skip_ws_s(thk);
                if (*thk == '"') {
                    notify_thinking(p);
                }
            }
            const char *txt = find_key_s(delta, "text");
            if (txt) {
                txt = skip_ws_s(txt);
                if (*txt == '"' && parse_json_str_s(&txt, delta_buf, sizeof(delta_buf))) {
                    emit_delta(p, delta_buf);
                }
            }
        }
        return;
    }

    if (p->use_lmstudio_native) {
        /* LM Studio /api/v1/chat SSE events:
         * reasoning.start / reasoning.delta -> notify thinking
         * message.delta                     -> emit content delta
         * chat.end                          -> save result.response_id
         */
        const char *ev_type = p->cur_event;
        char json_type[48] = {0};
        const char *tv = find_key_s(json, "type");
        if (tv) {
            tv = skip_ws_s(tv);
            if (*tv == '"') parse_json_str_s(&tv, json_type, sizeof(json_type));
        }
        const char *t = json_type[0] ? json_type : ev_type;

        if (strcmp(t, "reasoning.start") == 0 || strcmp(t, "reasoning.delta") == 0) {
            notify_thinking(p);
        } else if (strcmp(t, "message.delta") == 0) {
            const char *cv = find_key_s(json, "content");
            if (cv) {
                cv = skip_ws_s(cv);
                if (*cv == '"' && parse_json_str_s(&cv, delta_buf, sizeof(delta_buf))) {
                    emit_delta(p, delta_buf);
                }
            }
        } else if (strcmp(t, "chat.end") == 0) {
            const char *res = find_key_s(json, "result");
            const char *rid = res ? find_key_s(res, "response_id") : find_key_s(json, "response_id");
            if (rid) {
                rid = skip_ws_s(rid);
                if (*rid == '"') {
                    parse_json_str_s(&rid, p->response_id, sizeof(p->response_id));
                }
            }
        }
        return;
    }

    /* OpenAI / oMLX / LM Studio (/v1/chat/completions):
     * choices[0].delta.reasoning_content / .reasoning -> notify thinking
     * choices[0].delta.content                        -> emit content delta
     */
    const char *choices = find_key_s(json, "choices");
    if (choices) {
        const char *first = arr_first_s(choices);
        if (first) {
            const char *delta = find_key_s(first, "delta");
            if (delta) {
                const char *rc = find_key_s(delta, "reasoning_content");
                if (!rc) rc = find_key_s(delta, "reasoning");
                if (rc) {
                    rc = skip_ws_s(rc);
                    if (*rc == '"' && rc[1] != '"') {
                        notify_thinking(p);
                    }
                }
                const char *content = find_key_s(delta, "content");
                if (content) {
                    content = skip_ws_s(content);
                    if (*content == '"' && parse_json_str_s(&content, delta_buf, sizeof(delta_buf))) {
                        emit_delta(p, delta_buf);
                    }
                }
            }
        }
    }
}

static void process_sse_line(sse_parser_t *p, const char *line, size_t len) {
    while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) {
        len--;
    }
    if (len == 0) {
        p->cur_event[0] = '\0';
        return;
    }
    if (len >= 6 && strncmp(line, "event:", 6) == 0) {
        const char *v = line + 6;
        size_t rem = len - 6;
        while (rem > 0 && (*v == ' ' || *v == '\t')) { v++; rem--; }
        if (rem >= sizeof(p->cur_event)) rem = sizeof(p->cur_event) - 1;
        memcpy(p->cur_event, v, rem);
        p->cur_event[rem] = '\0';
    } else if (len >= 5 && strncmp(line, "data:", 5) == 0) {
        const char *v = line + 5;
        size_t rem = len - 5;
        while (rem > 0 && (*v == ' ' || *v == '\t')) { v++; rem--; }
        char *tmp = (char *)malloc(rem + 1);
        if (tmp) {
            memcpy(tmp, v, rem);
            tmp[rem] = '\0';
            handle_sse_data(p, tmp);
            free(tmp);
        }
    }
}

static void feed_body_bytes(sse_parser_t *p, const char *data, size_t len) {
    /* Capture error body when HTTP status is non-2xx */
    if (p->http_status < 200 || p->http_status >= 300) {
        if (p->raw_err_body.len < 2048) {
            jbuf_append_mem(&p->raw_err_body, data, len);
        }
        return;
    }

    for (size_t i = 0; i < len; i++) {
        char c = data[i];
        if (c == '\n') {
            process_sse_line(p, p->line_buf.data ? p->line_buf.data : "", p->line_buf.len);
            p->line_buf.len = 0;
            if (p->line_buf.data) p->line_buf.data[0] = '\0';
        } else {
            jbuf_append_char(&p->line_buf, c);
        }
    }
}

static void feed_chunked_bytes(sse_parser_t *p, const char *data, size_t len) {
    size_t i = 0;
    while (i < len && p->chunk_state != 3) {
        if (p->chunk_state == 0) {
            char c = data[i++];
            if (c == '\n') {
                size_t sz = 0;
                const char *s = p->chunk_line.data ? p->chunk_line.data : "";
                while (*s == ' ' || *s == '\t' || *s == '\r') s++;
                while (*s) {
                    int h = hex4_digit(*s);
                    if (h < 0) break;
                    sz = (sz << 4) | (size_t)h;
                    s++;
                }
                p->chunk_line.len = 0;
                if (p->chunk_line.data) p->chunk_line.data[0] = '\0';
                if (sz == 0) {
                    p->chunk_state = 3;
                } else {
                    p->chunk_rem = sz;
                    p->chunk_state = 1;
                }
            } else {
                jbuf_append_char(&p->chunk_line, c);
            }
        } else if (p->chunk_state == 1) {
            size_t avail = len - i;
            size_t take = (avail < p->chunk_rem) ? avail : p->chunk_rem;
            feed_body_bytes(p, data + i, take);
            i += take;
            p->chunk_rem -= take;
            if (p->chunk_rem == 0) {
                p->chunk_state = 2;
            }
        } else if (p->chunk_state == 2) {
            char c = data[i++];
            if (c == '\n') {
                p->chunk_state = 0;
            }
        }
    }
}

/* ---------------- Public API ---------------- */

void sse_parser_init(sse_parser_t *p, const llm_config_t *cfg,
                     sse_delta_fn on_delta, sse_thinking_fn on_thinking,
                     void *on_delta_ctx) {
    memset(p, 0, sizeof(*p));
    p->endpoint = cfg ? cfg->endpoint : LLM_EP_OPENAI;
    p->use_lmstudio_native = (cfg && cfg->endpoint == LLM_EP_LMSTUDIO &&
                              (cfg->follow_server || cfg->no_history));
    jbuf_init(&p->hdr_buf, 512);
    jbuf_init(&p->chunk_line, 32);
    jbuf_init(&p->line_buf, 512);
    jbuf_init(&p->full_reply, 1024);
    jbuf_init(&p->raw_err_body, 256);
    p->on_delta = on_delta;
    p->on_thinking = on_thinking;
    p->on_delta_ctx = on_delta_ctx;
}

void sse_parser_free(sse_parser_t *p) {
    if (!p) return;
    jbuf_free(&p->hdr_buf);
    jbuf_free(&p->chunk_line);
    jbuf_free(&p->line_buf);
    jbuf_free(&p->full_reply);
    jbuf_free(&p->raw_err_body);
}

void sse_parser_feed(sse_parser_t *p, const char *data, size_t len) {
    if (!p || !data || len == 0) return;

    if (!p->headers_done) {
        jbuf_append_mem(&p->hdr_buf, data, len);
        const char *buf = p->hdr_buf.data;
        size_t blen = p->hdr_buf.len;

        size_t hdr_end = 0;
        size_t body_start = 0;
        for (size_t i = 0; i + 3 < blen; i++) {
            if (buf[i] == '\r' && buf[i + 1] == '\n' &&
                buf[i + 2] == '\r' && buf[i + 3] == '\n') {
                hdr_end = i;
                body_start = i + 4;
                break;
            }
        }
        if (body_start == 0) {
            for (size_t i = 0; i + 1 < blen; i++) {
                if (buf[i] == '\n' && buf[i + 1] == '\n') {
                    hdr_end = i;
                    body_start = i + 2;
                    break;
                }
            }
        }
        if (body_start == 0) {
            return; /* Still reading HTTP headers */
        }

        const char *sp = (const char *)memchr(buf, ' ', hdr_end);
        if (sp && (size_t)(sp - buf) + 4 <= hdr_end) {
            while (sp < buf + hdr_end && *sp == ' ') sp++;
            if (isdigit((unsigned char)sp[0]) &&
                isdigit((unsigned char)sp[1]) &&
                isdigit((unsigned char)sp[2])) {
                p->http_status = (sp[0] - '0') * 100 +
                                 (sp[1] - '0') * 10 +
                                 (sp[2] - '0');
            }
        }
        p->is_chunked = headers_have_chunked(buf, hdr_end);
        p->headers_done = true;

        if (body_start < blen) {
            const char *rem = buf + body_start;
            size_t rem_len = blen - body_start;
            if (p->is_chunked) feed_chunked_bytes(p, rem, rem_len);
            else feed_body_bytes(p, rem, rem_len);
        }
        return;
    }

    if (p->is_chunked) {
        feed_chunked_bytes(p, data, len);
    } else {
        feed_body_bytes(p, data, len);
    }
}

void sse_parser_finish(sse_parser_t *p) {
    if (!p || !p->headers_done) return;
    if (p->line_buf.len > 0 && p->line_buf.data) {
        process_sse_line(p, p->line_buf.data, p->line_buf.len);
        p->line_buf.len = 0;
        p->line_buf.data[0] = '\0';
    }
}
