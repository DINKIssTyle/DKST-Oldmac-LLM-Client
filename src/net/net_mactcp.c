/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "net/net.h"

#include <Devices.h>
#include <Events.h>
#include <Files.h>
#include <Folders.h>
#include <Memory.h>
#include <Resources.h>
#include <MacTCP.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static short g_mactcp_refnum = 0;

bool net_mactcp_init(char *err_out, size_t err_cap) {
    if (g_mactcp_refnum != 0) return true;

    OSErr err = OpenDriver("\p.IPP", &g_mactcp_refnum);
    if (err != noErr) {
        g_mactcp_refnum = 0;
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "MacTCP driver (.IPP) not found (%d).", (int)err);
        }
        return false;
    }
    return true;
}

void net_mactcp_shutdown(void) {
    /* MacTCP .IPP driver stays open for system lifetime */
    g_mactcp_refnum = 0;
}

/*
 * Minimal MacTCP Domain Name Resolver (DNR) via standard 'dnrp' code resource.
 * Works on 68k MacTCP (System 7.1-7.5.x) and 68k Open Transport MacTCP compat (7.5.3-8.1)
 * without requiring external AddressXlation.h / DNR.c SDK files.
 */
#define kDnrOpenResolver   1L
#define kDnrCloseResolver  2L
#define kDnrStrToAddr      3L
#define kDnrCacheFault     (-23042)

#define NUM_ALT_ADDRS 4
typedef struct {
    long          rtnCode;
    char          cname[255];
    unsigned char pad;
    unsigned long addr[NUM_ALT_ADDRS];
} dnr_host_info_t;

typedef OSErr (*dnrp_open_fn)(long selector, char *fileName);
typedef OSErr (*dnrp_close_fn)(long selector);
typedef OSErr (*dnrp_str2addr_fn)(long selector, char *hostName,
                                  dnr_host_info_t *rtnStruct,
                                  void *resultProc, char *userDataPtr);

static pascal void dnr_done_proc(dnr_host_info_t *hi, char *userDataPtr) {
    (void)hi;
    if (userDataPtr) {
        *(volatile Boolean *)userDataPtr = true;
    }
}

static short open_dnrp_file_in_folder(OSType folderType) {
    short vRefNum = 0;
    long dirID = 0;
    if (FindFolder(kOnSystemDisk, folderType, kDontCreateFolder, &vRefNum, &dirID) != noErr) {
        return -1;
    }

    CInfoPBRec cpb;
    Str255 name;
    for (short idx = 1; ; idx++) {
        memset(&cpb, 0, sizeof(cpb));
        name[0] = 0;
        cpb.hFileInfo.ioNamePtr = name;
        cpb.hFileInfo.ioVRefNum = vRefNum;
        cpb.hFileInfo.ioDirID = dirID;
        cpb.hFileInfo.ioFDirIndex = idx;
        if (PBGetCatInfoSync(&cpb) != noErr) {
            break;
        }
        if ((cpb.hFileInfo.ioFlAttrib & 0x10) != 0) {
            continue; /* Skip subdirectories */
        }
        OSType creator = cpb.hFileInfo.ioFlFndrInfo.fdCreator;
        OSType ftype = cpb.hFileInfo.ioFlFndrInfo.fdType;
        if (creator == 'ztcp' || creator == 'mtcp' || creator == 'otcp' ||
            ftype == 'cdev' || ftype == 'INIT' || ftype == 'shlb') {
            short ref = HOpenResFile(vRefNum, dirID, name, fsRdPerm);
            if (ref != -1) {
                Handle h = Get1IndResource('dnrp', 1);
                if (h != NULL) {
                    return ref;
                }
                CloseResFile(ref);
            }
        }
    }
    return -1;
}

static bool mactcp_resolve_host(const char *host, ip_addr *ip_out,
                                net_idle_fn idle_cb, void *idle_ctx,
                                char *err_out, size_t err_cap) {
    uint32_t parsed = 0;
    if (net_parse_ipv4(host, &parsed)) {
        *ip_out = (ip_addr)parsed;
        return true;
    }

#if !defined(__m68k__)
    (void)idle_cb;
    (void)idle_ctx;
    if (err_out && err_cap > 0) {
        snprintf(err_out, err_cap, "MacTCP DNS fallback is 68k-only. Use Open Transport or numeric IP:port.");
    }
    return false;
#else
    short saved_res = CurResFile();
    short dnr_ref = -1;
    Handle dnr_h = GetIndResource('dnrp', 1);

    if (!dnr_h) {
        dnr_ref = open_dnrp_file_in_folder(kControlPanelFolderType);
        if (dnr_ref == -1) dnr_ref = open_dnrp_file_in_folder(kExtensionFolderType);
        if (dnr_ref == -1) dnr_ref = open_dnrp_file_in_folder(kSystemFolderType);
        if (dnr_ref != -1) {
            UseResFile(dnr_ref);
            dnr_h = Get1IndResource('dnrp', 1);
        }
    }

    if (!dnr_h) {
        UseResFile(saved_res);
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap,
                     "MacTCP DNS ('dnrp') not found. Please use numeric IP:port.");
        }
        return false;
    }

    DetachResource(dnr_h);
    if (dnr_ref != -1) {
        CloseResFile(dnr_ref);
    }
    UseResFile(saved_res);

    HLock(dnr_h);
    void *dnr_code = *dnr_h;

    OSErr err = ((dnrp_open_fn)dnr_code)(kDnrOpenResolver, NULL);
    if (err != noErr) {
        HUnlock(dnr_h);
        DisposeHandle(dnr_h);
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "MacTCP OpenResolver failed (%d).", (int)err);
        }
        return false;
    }

    dnr_host_info_t hinfo;
    memset(&hinfo, 0, sizeof(hinfo));
    volatile Boolean done = false;

    err = ((dnrp_str2addr_fn)dnr_code)(kDnrStrToAddr, (char *)host, &hinfo,
                                       (void *)dnr_done_proc, (char *)&done);
    if (err == kDnrCacheFault) {
        unsigned long deadline = TickCount() + (60ul * 15ul);
        while (!done && TickCount() < deadline) {
            if (idle_cb && !idle_cb(idle_ctx)) {
                ((dnrp_close_fn)dnr_code)(kDnrCloseResolver);
                HUnlock(dnr_h);
                DisposeHandle(dnr_h);
                if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Cancelled by user.");
                return false;
            }
        }
        err = done ? (OSErr)hinfo.rtnCode : commandTimeout;
    }

    ((dnrp_close_fn)dnr_code)(kDnrCloseResolver);
    HUnlock(dnr_h);
    DisposeHandle(dnr_h);

    if (err != noErr || hinfo.addr[0] == 0) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "DNS lookup failed for %s (%d).", host, (int)err);
        }
        return false;
    }

    *ip_out = (ip_addr)hinfo.addr[0];
    return true;
#endif
}

static OSErr mactcp_pb_wait(TCPiopb *pb, net_idle_fn idle_cb, void *idle_ctx,
                            unsigned long timeout_ticks, bool *cancelled) {
    *cancelled = false;
    OSErr err = PBControlAsync((ParmBlkPtr)pb);
    if (err != noErr) return err;

    unsigned long deadline = TickCount() + timeout_ticks;
    while (pb->ioResult > 0) {
        if (idle_cb && !idle_cb(idle_ctx)) {
            *cancelled = true;
            return userCanceledErr;
        }
        if (TickCount() > deadline) {
            return commandTimeout;
        }
    }
    return pb->ioResult;
}

bool net_mactcp_tcp_stream(const char *host, uint16_t port,
                           const char *req_data, size_t req_len,
                           net_chunk_fn chunk_cb, void *chunk_ctx,
                           net_idle_fn idle_cb, void *idle_ctx,
                           char *err_out, size_t err_cap) {
    if (g_mactcp_refnum == 0 && !net_mactcp_init(err_out, err_cap)) {
        return false;
    }

    ip_addr remote_ip = 0;
    if (!mactcp_resolve_host(host, &remote_ip, idle_cb, idle_ctx, err_out, err_cap)) {
        return false;
    }

    const unsigned long rcv_buf_size = 16384;
    Ptr rcv_buf = NewPtr(rcv_buf_size);
    if (!rcv_buf) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "Out of memory for MacTCP buffer.");
        return false;
    }

    TCPiopb pb;
    memset(&pb, 0, sizeof(pb));
    pb.ioCRefNum = g_mactcp_refnum;
    pb.csCode = TCPCreate;
    pb.csParam.create.rcvBuff = rcv_buf;
    pb.csParam.create.rcvBuffLen = rcv_buf_size;

    OSErr err = PBControlSync((ParmBlkPtr)&pb);
    if (err != noErr) {
        DisposePtr(rcv_buf);
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "MacTCP TCPCreate failed (%d).", (int)err);
        return false;
    }
    StreamPtr stream = pb.tcpStream;

    /* Active Open */
    bool cancelled = false;
    memset(&pb, 0, sizeof(pb));
    pb.ioCRefNum = g_mactcp_refnum;
    pb.tcpStream = stream;
    pb.csCode = TCPActiveOpen;
    pb.csParam.open.remoteHost = remote_ip;
    pb.csParam.open.remotePort = port;
    pb.csParam.open.commandTimeoutValue = 20;

    err = mactcp_pb_wait(&pb, idle_cb, idle_ctx, 60ul * 25ul, &cancelled);
    if (err != noErr) {
        goto fail_release;
    }

    /* Send Request */
    wdsEntry wds[2];
    wds[0].length = (unsigned short)(req_len > 32767 ? 32767 : req_len);
    wds[0].ptr = (Ptr)req_data;
    wds[1].length = 0;
    wds[1].ptr = NULL;

    size_t sent = 0;
    while (sent < req_len) {
        size_t chunk_len = req_len - sent;
        if (chunk_len > 16384) chunk_len = 16384;
        wds[0].length = (unsigned short)chunk_len;
        wds[0].ptr = (Ptr)(req_data + sent);
        wds[1].length = 0;
        wds[1].ptr = NULL;

        memset(&pb, 0, sizeof(pb));
        pb.ioCRefNum = g_mactcp_refnum;
        pb.tcpStream = stream;
        pb.csCode = TCPSend;
        pb.csParam.send.wdsPtr = (Ptr)wds;
        pb.csParam.send.pushFlag = 1;

        err = mactcp_pb_wait(&pb, idle_cb, idle_ctx, 60ul * 30ul, &cancelled);
        if (err != noErr) {
            goto fail_close;
        }
        sent += chunk_len;
    }

    /* Receive Response Stream (smaller chunks for responsive real-time SSE deltas) */
    char chunk[1024];
    size_t total_got = 0;
    for (;;) {
        memset(&pb, 0, sizeof(pb));
        pb.ioCRefNum = g_mactcp_refnum;
        pb.tcpStream = stream;
        pb.csCode = TCPRcv;
        pb.csParam.receive.commandTimeoutValue = 120;
        pb.csParam.receive.rcvBuff = (Ptr)chunk;
        pb.csParam.receive.rcvBuffLen = sizeof(chunk);

        err = mactcp_pb_wait(&pb, idle_cb, idle_ctx, 60ul * 125ul, &cancelled);
        if (err == noErr) {
            size_t got = (size_t)pb.csParam.receive.rcvBuffLen;
            if (got == 0) break;
            total_got += got;
            if (chunk_cb && !chunk_cb(chunk, got, chunk_ctx)) {
                break;
            }
        } else if (err == connectionClosing || err == connectionTerminated) {
            err = noErr;
            break;
        } else {
            goto fail_close;
        }
    }

    /* Close and Release */
    memset(&pb, 0, sizeof(pb));
    pb.ioCRefNum = g_mactcp_refnum;
    pb.tcpStream = stream;
    pb.csCode = TCPClose;
    pb.csParam.close.ulpTimeoutValue = 5;
    PBControlSync((ParmBlkPtr)&pb);

    memset(&pb, 0, sizeof(pb));
    pb.ioCRefNum = g_mactcp_refnum;
    pb.tcpStream = stream;
    pb.csCode = TCPRelease;
    PBControlSync((ParmBlkPtr)&pb);

    DisposePtr(rcv_buf);
    return (total_got > 0);

fail_close:
    memset(&pb, 0, sizeof(pb));
    pb.ioCRefNum = g_mactcp_refnum;
    pb.tcpStream = stream;
    pb.csCode = TCPAbort;
    PBControlSync((ParmBlkPtr)&pb);

fail_release:
    memset(&pb, 0, sizeof(pb));
    pb.ioCRefNum = g_mactcp_refnum;
    pb.tcpStream = stream;
    pb.csCode = TCPRelease;
    PBControlSync((ParmBlkPtr)&pb);
    DisposePtr(rcv_buf);

    if (err_out && err_cap > 0) {
        if (cancelled) {
            snprintf(err_out, err_cap, "Cancelled by user.");
        } else {
            snprintf(err_out, err_cap, "MacTCP error (%d).", (int)err);
        }
    }
    return false;
}
