/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "net/http_client.h"

#include <stdlib.h>
#include <stdio.h>

bool http_client_send(const char *host_port,
                      const char *raw_request, size_t raw_request_len,
                      http_response_t *resp_out,
                      net_idle_fn idle_cb, void *idle_ctx,
                      char *err_out, size_t err_cap) {
    char host[128];
    uint16_t port = 80;
    if (!http_parse_host_port(host_port, host, sizeof(host), &port)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "Invalid Host:Port format.");
        }
        return false;
    }

    char *raw_resp = NULL;
    size_t raw_resp_len = 0;
    if (!net_tcp_exchange(host, port, raw_request, raw_request_len,
                          &raw_resp, &raw_resp_len,
                          idle_cb, idle_ctx, err_out, err_cap)) {
        return false;
    }

    bool ok = http_parse_response(raw_resp, raw_resp_len, resp_out);
    free(raw_resp);

    if (!ok && err_out && err_cap > 0) {
        snprintf(err_out, err_cap, "Invalid HTTP response from server.");
    }
    return ok;
}

bool http_client_stream(const char *host_port,
                        const char *raw_request, size_t raw_request_len,
                        net_chunk_fn chunk_cb, void *chunk_ctx,
                        net_idle_fn idle_cb, void *idle_ctx,
                        char *err_out, size_t err_cap) {
    char host[128];
    uint16_t port = 80;
    if (!http_parse_host_port(host_port, host, sizeof(host), &port)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "Invalid Host:Port format.");
        }
        return false;
    }
    return net_tcp_stream(host, port, raw_request, raw_request_len,
                          chunk_cb, chunk_ctx,
                          idle_cb, idle_ctx, err_out, err_cap);
}
