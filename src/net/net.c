/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "net/net.h"

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

static net_backend_t g_backend = NET_BACKEND_NONE;

bool net_parse_ipv4(const char *str, uint32_t *ip_out) {
    if (!str || !ip_out) return false;
    unsigned int parts[4] = {0, 0, 0, 0};
    int idx = 0;
    const char *p = str;

    while (*p && idx < 4) {
        if (!isdigit((unsigned char)*p)) return false;
        unsigned int val = 0;
        while (isdigit((unsigned char)*p)) {
            val = val * 10u + (unsigned int)(*p - '0');
            if (val > 255u) return false;
            p++;
        }
        parts[idx++] = val;
        if (idx < 4) {
            if (*p != '.') return false;
            p++;
        }
    }
    if (idx != 4 || *p != '\0') return false;

    *ip_out = ((uint32_t)parts[0] << 24) |
              ((uint32_t)parts[1] << 16) |
              ((uint32_t)parts[2] << 8)  |
              (uint32_t)parts[3];
    return true;
}

bool net_init(char *err_out, size_t err_cap) {
    if (g_backend != NET_BACKEND_NONE) {
        return true;
    }

    if (net_ot_available()) {
        if (net_ot_init(err_out, err_cap)) {
            g_backend = NET_BACKEND_OT;
            return true;
        }
    }

    if (net_mactcp_init(err_out, err_cap)) {
        g_backend = NET_BACKEND_MACTCP;
        return true;
    }

    if (err_out && err_cap > 0 && err_out[0] == '\0') {
        snprintf(err_out, err_cap, "Neither Open Transport nor MacTCP is available.");
    }
    return false;
}

void net_shutdown(void) {
    if (g_backend == NET_BACKEND_OT) {
        net_ot_shutdown();
    } else if (g_backend == NET_BACKEND_MACTCP) {
        net_mactcp_shutdown();
    }
    g_backend = NET_BACKEND_NONE;
}

net_backend_t net_get_backend(void) {
    return g_backend;
}

const char *net_backend_name(void) {
    switch (g_backend) {
        case NET_BACKEND_OT:     return "Open Transport";
        case NET_BACKEND_MACTCP: return "MacTCP";
        default:                 return "Offline";
    }
}

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   oom;
} net_accum_t;

static bool accum_chunk_cb(const char *chunk, size_t len, void *ctx) {
    net_accum_t *a = (net_accum_t *)ctx;
    if (a->oom) return false;
    if (a->len + len + 1 > a->cap) {
        size_t new_cap = a->cap ? a->cap * 2 : 8192;
        while (new_cap < a->len + len + 1) new_cap *= 2;
        char *nb = (char *)realloc(a->buf, new_cap);
        if (!nb) {
            a->oom = true;
            return false;
        }
        a->buf = nb;
        a->cap = new_cap;
    }
    memcpy(a->buf + a->len, chunk, len);
    a->len += len;
    a->buf[a->len] = '\0';
    return true;
}

bool net_tcp_stream(const char *host, uint16_t port,
                    const char *req_data, size_t req_len,
                    net_chunk_fn chunk_cb, void *chunk_ctx,
                    net_idle_fn idle_cb, void *idle_ctx,
                    char *err_out, size_t err_cap) {
    if (g_backend == NET_BACKEND_NONE) {
        if (!net_init(err_out, err_cap)) {
            return false;
        }
    }

    if (g_backend == NET_BACKEND_OT) {
        return net_ot_tcp_stream(host, port, req_data, req_len,
                                 chunk_cb, chunk_ctx,
                                 idle_cb, idle_ctx, err_out, err_cap);
    }
    if (g_backend == NET_BACKEND_MACTCP) {
        return net_mactcp_tcp_stream(host, port, req_data, req_len,
                                     chunk_cb, chunk_ctx,
                                     idle_cb, idle_ctx, err_out, err_cap);
    }

    if (err_out && err_cap > 0) {
        snprintf(err_out, err_cap, "Network backend not initialized.");
    }
    return false;
}

bool net_tcp_exchange(const char *host, uint16_t port,
                      const char *req_data, size_t req_len,
                      char **resp_out, size_t *resp_len_out,
                      net_idle_fn idle_cb, void *idle_ctx,
                      char *err_out, size_t err_cap) {
    *resp_out = NULL;
    *resp_len_out = 0;

    net_accum_t acc = { NULL, 0, 0, false };
    bool ok = net_tcp_stream(host, port, req_data, req_len,
                             accum_chunk_cb, &acc,
                             idle_cb, idle_ctx, err_out, err_cap);
    if (!ok || acc.oom || !acc.buf || acc.len == 0) {
        free(acc.buf);
        if (acc.oom && err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "Out of memory.");
        }
        return false;
    }

    *resp_out = acc.buf;
    *resp_len_out = acc.len;
    return true;
}
