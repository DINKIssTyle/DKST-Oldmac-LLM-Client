/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef HTTP_CLIENT_H
#define HTTP_CLIENT_H

#include <stddef.h>
#include <stdbool.h>
#include "core/http_parser.h"
#include "net/net.h"

/*
 * Sends a pre-built HTTP/1.1 request to "host:port" and parses the response.
 * Caller must free resp_out via http_response_free().
 */
bool http_client_send(const char *host_port,
                      const char *raw_request, size_t raw_request_len,
                      http_response_t *resp_out,
                      net_idle_fn idle_cb, void *idle_ctx,
                      char *err_out, size_t err_cap);

/*
 * Sends a pre-built HTTP/1.1 request and streams raw response bytes to chunk_cb.
 */
bool http_client_stream(const char *host_port,
                        const char *raw_request, size_t raw_request_len,
                        net_chunk_fn chunk_cb, void *chunk_ctx,
                        net_idle_fn idle_cb, void *idle_ctx,
                        char *err_out, size_t err_cap);

#endif /* HTTP_CLIENT_H */
