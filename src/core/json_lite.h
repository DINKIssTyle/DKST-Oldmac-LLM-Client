/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef JSON_LITE_H
#define JSON_LITE_H

#include <stddef.h>
#include <stdbool.h>

/* Growable string buffer for JSON building */
typedef struct {
    char  *data;
    size_t len;
    size_t cap;
    bool   oom;
} jbuf_t;

void jbuf_init(jbuf_t *b, size_t initial_cap);
void jbuf_free(jbuf_t *b);
bool jbuf_append_mem(jbuf_t *b, const char *s, size_t n);
bool jbuf_append_str(jbuf_t *b, const char *s);
bool jbuf_append_char(jbuf_t *b, char c);
bool jbuf_append_json_string(jbuf_t *b, const char *s);
bool jbuf_append_int(jbuf_t *b, long v);

/*
 * Extracts text from OpenAI / oMLX / LM Studio (/v1/chat/completions):
 * choices[0].message.content
 */
bool json_extract_openai_content(const char *json, char *out, size_t out_cap);

/*
 * Extracts text and response_id from LM Studio native stateful API (/api/v1/chat):
 * output[].content (where type == "message") and top-level response_id.
 * response_id_out may be NULL or empty if server omitted it (e.g. store: false).
 */
bool json_extract_lmstudio_chat(const char *json,
                                char *content_out, size_t content_cap,
                                char *response_id_out, size_t response_id_cap);

/*
 * Extracts text from Anthropic (/v1/messages):
 * content[].text (where type == "text")
 */
bool json_extract_anthropic_content(const char *json, char *out, size_t out_cap);

/*
 * Extracts model IDs from GET /v1/models (data[].id).
 * Writes up to max_models strings (each max_id_len bytes) and returns count.
 */
size_t json_extract_models(const char *json,
                           char *models_buf, size_t max_models, size_t max_id_len);

/*
 * Extracts error message from {"error": {"message": "..."}} or {"error": "..."}.
 */
bool json_extract_error_message(const char *json, char *out, size_t out_cap);

/*
 * Extracts Base64-encoded image from:
 *  1. OpenAI/oMLX/LM Studio /v1/images/generations: data[0].b64_json
 *  2. Any embedded Data URI in JSON or Markdown: data:image/<type>;base64,<b64>
 * Allocates a malloc'd NUL-terminated base64 string into *b64_out (caller frees).
 */
bool json_extract_image_b64(const char *text,
                            char *mime_out, size_t mime_cap,
                            char **b64_out, size_t *b64_len_out);

#endif /* JSON_LITE_H */
