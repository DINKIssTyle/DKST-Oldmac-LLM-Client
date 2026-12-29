/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef HTTP_PARSER_H
#define HTTP_PARSER_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

typedef struct {
    int    status_code;
    char  *body;
    size_t body_len;
} http_response_t;

/*
 * Parses "host:port" (also tolerates optional "http://" prefix and trailing "/").
 * Defaults port to 80 if omitted.
 */
bool http_parse_host_port(const char *input,
                          char *host_out, size_t host_cap,
                          uint16_t *port_out);

/*
 * Parses a raw HTTP/1.x response into status_code and decoded body
 * (handles both Content-Length and Transfer-Encoding: chunked).
 * Caller must free resp with http_response_free().
 */
bool http_parse_response(const char *raw, size_t raw_len, http_response_t *resp);

void http_response_free(http_response_t *resp);

#endif /* HTTP_PARSER_H */
