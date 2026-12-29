/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef NET_H
#define NET_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

/*
 * Idle callback invoked periodically during network I/O to preserve
 * Classic Mac OS cooperative multitasking and allow user cancellation (Cmd+.).
 * Return false to abort the ongoing network operation.
 */
typedef bool (*net_idle_fn)(void *ctx);

/*
 * Streaming data callback invoked whenever a TCP chunk arrives.
 * Return false to abort the stream early.
 */
typedef bool (*net_chunk_fn)(const char *chunk, size_t len, void *ctx);

typedef enum {
    NET_BACKEND_NONE = 0,
    NET_BACKEND_OT = 1,
    NET_BACKEND_MACTCP = 2
} net_backend_t;

/* Initializes networking (detects Open Transport first, falls back to MacTCP). */
bool net_init(char *err_out, size_t err_cap);
void net_shutdown(void);
net_backend_t net_get_backend(void);
const char *net_backend_name(void);

/* Parses dotted IPv4 string ("192.168.0.10") into host-order uint32_t. */
bool net_parse_ipv4(const char *str, uint32_t *ip_out);

/*
 * Connects to host:port over TCP, sends req_data[0..req_len-1], reads until
 * server closes connection, and returns malloc'd response buffer in *resp_out.
 */
bool net_tcp_exchange(const char *host, uint16_t port,
                      const char *req_data, size_t req_len,
                      char **resp_out, size_t *resp_len_out,
                      net_idle_fn idle_cb, void *idle_ctx,
                      char *err_out, size_t err_cap);

bool net_tcp_stream(const char *host, uint16_t port,
                    const char *req_data, size_t req_len,
                    net_chunk_fn chunk_cb, void *chunk_ctx,
                    net_idle_fn idle_cb, void *idle_ctx,
                    char *err_out, size_t err_cap);

/* Internal backend entry points */
bool net_ot_available(void);
bool net_ot_init(char *err_out, size_t err_cap);
void net_ot_shutdown(void);
bool net_ot_tcp_stream(const char *host, uint16_t port,
                       const char *req_data, size_t req_len,
                       net_chunk_fn chunk_cb, void *chunk_ctx,
                       net_idle_fn idle_cb, void *idle_ctx,
                       char *err_out, size_t err_cap);

bool net_mactcp_init(char *err_out, size_t err_cap);
void net_mactcp_shutdown(void);
bool net_mactcp_tcp_stream(const char *host, uint16_t port,
                           const char *req_data, size_t req_len,
                           net_chunk_fn chunk_cb, void *chunk_ctx,
                           net_idle_fn idle_cb, void *idle_ctx,
                           char *err_out, size_t err_cap);

#endif /* NET_H */
