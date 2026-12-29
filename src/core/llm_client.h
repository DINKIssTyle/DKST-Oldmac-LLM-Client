/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef LLM_CLIENT_H
#define LLM_CLIENT_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "core/json_lite.h"

#define LLM_MAX_MODELS          64
#define LLM_MAX_MODEL_ID_LEN    128
#define LLM_MAX_HOST_LEN        128
#define LLM_MAX_APIKEY_LEN      192
#define LLM_MAX_SYS_PROMPT_LEN  1024
#define LLM_MAX_TEMP_LEN        16
#define LLM_MAX_RESP_ID_LEN     128
#define LLM_MAX_STORED_MSGS     64   /* Safety cap for 68k RAM */
#define LLM_MAX_IMAGE_BYTES     (1024u * 1024u) /* 1 MB safety cap for Classic Mac */

typedef struct {
    uint8_t *bytes;
    size_t   len;
    char     mime[32];
    char     filename[64];
} llm_image_t;

void llm_image_free(llm_image_t *img);

typedef enum {
    LLM_EP_OPENAI = 0,
    LLM_EP_OMLX = 1,
    LLM_EP_LMSTUDIO = 2,
    LLM_EP_ANTHROPIC = 3
} llm_endpoint_t;

typedef enum {
    LLM_THINK_AUTO   = 0,
    LLM_THINK_OFF    = 1,
    LLM_THINK_LOW    = 2,
    LLM_THINK_MEDIUM = 3,
    LLM_THINK_HIGH   = 4
} llm_thinking_t;

typedef struct {
    llm_endpoint_t endpoint;
    char host_port[LLM_MAX_HOST_LEN];          /* e.g. "192.168.0.10:1234" */
    char api_key[LLM_MAX_APIKEY_LEN];          /* Optional */
    char model[LLM_MAX_MODEL_ID_LEN];          /* Selected model ID */
    char system_prompt[LLM_MAX_SYS_PROMPT_LEN];/* UTF-8, optional */
    char temperature[LLM_MAX_TEMP_LEN];        /* Empty = auto (omit field) */
    int  max_history_turns;                    /* Used when both flags are false */
    bool no_history;                           /* Checkbox 1: send no history */
    bool follow_server;                        /* Checkbox 2: follow server / stateful */
    llm_thinking_t thinking;                   /* Reasoning / thinking effort */
    char font_name[64];                        /* Empty = system applFont */
    int  font_size;                            /* Default 12 */
    bool streaming;                            /* Real-time SSE streaming (default true) */
} llm_config_t;

typedef struct {
    bool  is_user;
    char *utf8_text;
} llm_msg_t;

typedef struct {
    llm_msg_t msgs[LLM_MAX_STORED_MSGS];
    size_t    msg_count;
    char      lmstudio_response_id[LLM_MAX_RESP_ID_LEN];
} llm_session_t;

void llm_config_init_defaults(llm_config_t *cfg);
const char *llm_endpoint_name(llm_endpoint_t ep);
bool llm_model_supports_thinking(const char *model_id);

void llm_session_init(llm_session_t *sess);
void llm_session_clear(llm_session_t *sess);
bool llm_session_append(llm_session_t *sess, bool is_user, const char *utf8_text);
void llm_session_set_response_id(llm_session_t *sess, const char *resp_id);

/*
 * Builds a complete HTTP/1.1 GET request to fetch models from the configured endpoint.
 */
bool llm_build_models_request(const llm_config_t *cfg, jbuf_t *http_req);

/*
 * Builds a complete HTTP/1.1 POST request for a chat turn (text only).
 */
bool llm_build_chat_request(const llm_config_t *cfg,
                            const llm_session_t *sess,
                            const char *user_utf8,
                            jbuf_t *http_req);

/*
 * Builds a complete HTTP/1.1 POST request for a chat turn with optional Vision image.
 * Supports OpenAI/oMLX/LM Studio (/v1/chat/completions), LM Studio native (/api/v1/chat),
 * and Anthropic (/v1/messages) multimodal image payloads.
 */
bool llm_build_chat_request_ex(const llm_config_t *cfg,
                               const llm_session_t *sess,
                               const char *user_utf8,
                               const llm_image_t *image_opt,
                               jbuf_t *http_req);

/*
 * Builds a POST /v1/images/generations request (for "/image <prompt>" command).
 */
bool llm_build_image_gen_request(const llm_config_t *cfg,
                                 const char *prompt_utf8,
                                 jbuf_t *http_req);

/*
 * Extracts and Base64-decodes an image from an HTTP response body (either
 * /v1/images/generations b64_json or embedded data:image/...;base64,... URI).
 * Caller must free img_out via llm_image_free().
 */
bool llm_extract_response_image(const char *body, llm_image_t *img_out);

/*
 * Parses the HTTP response body from a chat request.
 * On success, fills reply_out (UTF-8) and optionally new_resp_id_out (for LM Studio stateful).
 * On failure, fills err_out with a human-readable error message.
 */
bool llm_parse_chat_response(const llm_config_t *cfg,
                             int http_status,
                             const char *body,
                             char *reply_out, size_t reply_cap,
                             char *new_resp_id_out, size_t new_resp_id_cap,
                             char *err_out, size_t err_cap);

#endif /* LLM_CLIENT_H */
