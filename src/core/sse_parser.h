/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef SSE_PARSER_H
#define SSE_PARSER_H

#include <stddef.h>
#include <stdbool.h>
#include "core/llm_client.h"

typedef void (*sse_delta_fn)(const char *utf8_delta, size_t len, void *ctx);
typedef void (*sse_thinking_fn)(void *ctx);

typedef struct {
    llm_endpoint_t endpoint;
    bool           use_lmstudio_native;

    /* HTTP header parsing state */
    bool           headers_done;
    int            http_status;
    bool           is_chunked;
    jbuf_t         hdr_buf;

    /* Chunked transfer-encoding state */
    int            chunk_state; /* 0=size line, 1=data, 2=trailing CRLF, 3=done */
    size_t         chunk_rem;
    jbuf_t         chunk_line;

    /* SSE line buffer & current event name */
    jbuf_t         line_buf;
    char           cur_event[48];

    /* Accumulated full reply + response_id + raw body (for error diagnostics) */
    jbuf_t         full_reply;
    jbuf_t         raw_err_body;
    char           response_id[LLM_MAX_RESP_ID_LEN];
    bool           got_any_delta;

    sse_delta_fn    on_delta;
    sse_thinking_fn on_thinking;
    void           *on_delta_ctx;
} sse_parser_t;

void sse_parser_init(sse_parser_t *p, const llm_config_t *cfg,
                     sse_delta_fn on_delta, sse_thinking_fn on_thinking,
                     void *on_delta_ctx);
void sse_parser_free(sse_parser_t *p);

/* Feed raw TCP bytes from the HTTP response as they arrive. */
void sse_parser_feed(sse_parser_t *p, const char *data, size_t len);

/* Call once TCP stream closes to flush any final line. */
void sse_parser_finish(sse_parser_t *p);

#endif /* SSE_PARSER_H */
