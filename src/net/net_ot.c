/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "net/net.h"

#if !defined(__powerpc__) && !defined(__ppc__)
/*
 * On 68k Classic Mac OS, Open Transport static stubs depend on Apple ASLM.
 * 68k uses the MacTCP (.IPP) backend, which works natively on System 7.1-7.5.x
 * and via Open Transport's built-in MacTCP compatibility layer on 7.5.3-8.1.
 */
bool net_ot_available(void) { return false; }
bool net_ot_init(char *err_out, size_t err_cap) { (void)err_out; (void)err_cap; return false; }
void net_ot_shutdown(void) {}
bool net_ot_tcp_stream(const char *host, uint16_t port,
                       const char *req_data, size_t req_len,
                       net_chunk_fn chunk_cb, void *chunk_ctx,
                       net_idle_fn idle_cb, void *idle_ctx,
                       char *err_out, size_t err_cap) {
    (void)host; (void)port; (void)req_data; (void)req_len;
    (void)chunk_cb; (void)chunk_ctx; (void)idle_cb; (void)idle_ctx;
    (void)err_out; (void)err_cap;
    return false;
}
#else

#include <Gestalt.h>
#include <OpenTransport.h>
#include <OpenTptInternet.h>
#include <Events.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static bool g_ot_inited = false;

bool net_ot_available(void) {
    long attr = 0;
    if (Gestalt(gestaltOpenTpt, &attr) != noErr) {
        return false;
    }
    return ((attr & gestaltOpenTptPresentMask) != 0) &&
           ((attr & gestaltOpenTptTCPPresentMask) != 0);
}

bool net_ot_init(char *err_out, size_t err_cap) {
    if (g_ot_inited) return true;
    OSStatus err = InitOpenTransport();
    if (err != noErr) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "InitOpenTransport failed (%ld).", (long)err);
        }
        return false;
    }
    g_ot_inited = true;
    return true;
}

void net_ot_shutdown(void) {
    if (g_ot_inited) {
        CloseOpenTransport();
        g_ot_inited = false;
    }
}

static bool ot_resolve_host(const char *host, InetHost *addr_out,
                            char *err_out, size_t err_cap) {
    uint32_t ip = 0;
    if (net_parse_ipv4(host, &ip)) {
        *addr_out = (InetHost)ip;
        return true;
    }

    OSStatus err = noErr;
    InetSvcRef svc = OTOpenInternetServices(kDefaultInternetServicesPath, 0, &err);
    if (err != noErr || svc == kOTInvalidProviderRef) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "OT DNS service open failed (%ld).", (long)err);
        }
        return false;
    }

    InetHostInfo hinfo;
    memset(&hinfo, 0, sizeof(hinfo));
    err = OTInetStringToAddress(svc, (char *)host, &hinfo);
    OTCloseProvider(svc);

    if (err != noErr || hinfo.addrs[0] == 0) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "DNS lookup failed for %s (%ld).", host, (long)err);
        }
        return false;
    }

    *addr_out = hinfo.addrs[0];
    return true;
}

bool net_ot_tcp_stream(const char *host, uint16_t port,
                       const char *req_data, size_t req_len,
                       net_chunk_fn chunk_cb, void *chunk_ctx,
                       net_idle_fn idle_cb, void *idle_ctx,
                       char *err_out, size_t err_cap) {
    InetHost ip = 0;
    if (!ot_resolve_host(host, &ip, err_out, err_cap)) {
        return false;
    }

    OSStatus err = noErr;
    EndpointRef ep = OTOpenEndpoint(OTCreateConfiguration(kTCPName), 0, NULL, &err);
    if (err != noErr || ep == kOTInvalidEndpointRef) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "OTOpenEndpoint failed (%ld).", (long)err);
        }
        return false;
    }

    err = OTSetSynchronous(ep);
    if (err == noErr) {
        err = OTSetBlocking(ep);
    }
    if (err == noErr) {
        err = OTBind(ep, NULL, NULL);
    }
    if (err != noErr) {
        OTCloseProvider(ep);
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "OTBind failed (%ld).", (long)err);
        }
        return false;
    }

    InetAddress destAddr;
    OTInitInetAddress(&destAddr, port, ip);

    TCall sndCall;
    memset(&sndCall, 0, sizeof(sndCall));
    sndCall.addr.buf = (UInt8 *)&destAddr;
    sndCall.addr.len = sizeof(destAddr);

    /* Switch to non-blocking during connect/send/recv so idle_cb stays responsive */
    OTSetNonBlocking(ep);

    err = OTConnect(ep, &sndCall, NULL);
    if (err == kOTNoDataErr) {
        unsigned long deadline = TickCount() + (60ul * 20ul); /* 20s connect timeout */
        while (TickCount() < deadline) {
            if (idle_cb && !idle_cb(idle_ctx)) {
                OTCloseProvider(ep);
                if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Cancelled by user.");
                return false;
            }
            OTResult look = OTLook(ep);
            if (look == T_CONNECT) {
                err = OTRcvConnect(ep, NULL);
                break;
            } else if (look == T_DISCONNECT) {
                OTRcvDisconnect(ep, NULL);
                err = kOTLookErr;
                break;
            }
        }
    }

    if (err != noErr) {
        OTCloseProvider(ep);
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "OTConnect failed (%ld).", (long)err);
        }
        return false;
    }

    /* Send full HTTP request */
    size_t sent = 0;
    while (sent < req_len) {
        if (idle_cb && !idle_cb(idle_ctx)) {
            OTCloseProvider(ep);
            if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Cancelled by user.");
            return false;
        }
        OTResult r = OTSnd(ep, (void *)(req_data + sent), req_len - sent, 0);
        if (r > 0) {
            sent += (size_t)r;
        } else if (r == kOTFlowErr) {
            continue;
        } else {
            OTCloseProvider(ep);
            if (err_out && err_cap > 0) {
                snprintf(err_out, err_cap, "OTSnd failed (%ld).", (long)r);
            }
            return false;
        }
    }

    /* Receive response stream until orderly release / disconnect */
    char chunk[1024];
    size_t total_got = 0;
    unsigned long last_activity = TickCount();
    const unsigned long timeout_ticks = 60ul * 120ul; /* 120s for slow local LLMs */

    for (;;) {
        if (idle_cb && !idle_cb(idle_ctx)) {
            OTCloseProvider(ep);
            if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Cancelled by user.");
            return false;
        }

        OTFlags flags = 0;
        OTResult r = OTRcv(ep, chunk, sizeof(chunk), &flags);
        if (r > 0) {
            last_activity = TickCount();
            total_got += (size_t)r;
            if (chunk_cb && !chunk_cb(chunk, (size_t)r, chunk_ctx)) {
                OTCloseProvider(ep);
                return true;
            }
        } else if (r == kOTNoDataErr) {
            if (TickCount() - last_activity > timeout_ticks) {
                OTCloseProvider(ep);
                if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Response timed out.");
                return false;
            }
        } else if (r == kOTLookErr) {
            OTResult look = OTLook(ep);
            if (look == T_ORDREL) {
                OTRcvOrderlyDisconnect(ep);
                break;
            } else if (look == T_DISCONNECT) {
                OTRcvDisconnect(ep, NULL);
                break;
            }
        } else {
            break;
        }
    }

    OTSndOrderlyDisconnect(ep);
    OTCloseProvider(ep);
    return (total_got > 0);
}

#endif /* __powerpc__ */
