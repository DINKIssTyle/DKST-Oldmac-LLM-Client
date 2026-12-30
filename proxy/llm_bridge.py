#!/usr/bin/env python3
# Created by DINKIssTyle on 2026.
# Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
"""
Lightweight HTTP -> HTTPS reverse proxy bridge for Classic Mac OS (68k/PPC).
Zero third-party dependencies (Python 3 standard library only).

Examples:
  python3 proxy/llm_bridge.py --port 8080 --target https://api.openai.com
  python3 proxy/llm_bridge.py --port 8081 --target https://api.anthropic.com
"""

import argparse
import http.server
import ssl
import urllib.error
import urllib.request

FORWARD_REQ_HEADERS = (
    "content-type",
    "accept",
    "authorization",
    "x-api-key",
    "anthropic-version",
)


class BridgeHandler(http.server.BaseHTTPRequestHandler):
    target_base = "https://api.openai.com"
    ssl_context = ssl.create_default_context()

    def _forward(self, method: str) -> None:
        url = self.target_base.rstrip("/") + self.path
        body = None
        length = int(self.headers.get("Content-Length", "0") or "0")
        if length > 0:
            body = self.rfile.read(length)

        headers = {"User-Agent": "DKST-LLM-Chat-for-Macintosh-Bridge/1.0"}
        for key in FORWARD_REQ_HEADERS:
            val = self.headers.get(key)
            if val is not None:
                headers[key] = val

        req = urllib.request.Request(url, data=body, headers=headers, method=method)
        try:
            with urllib.request.urlopen(req, context=self.ssl_context, timeout=120) as resp:
                ctype = resp.headers.get("Content-Type", "application/json")
                if "text/event-stream" in ctype.lower():
                    self.send_response(resp.status)
                    self.send_header("Content-Type", ctype)
                    self.send_header("Connection", "close")
                    self.end_headers()
                    while True:
                        chunk = resp.read(256)
                        if not chunk:
                            break
                        self.wfile.write(chunk)
                        self.wfile.flush()
                else:
                    data = resp.read()
                    self._send_reply(resp.status, ctype, data)
        except urllib.error.HTTPError as e:
            data = e.read()
            self._send_reply(e.code, e.headers.get("Content-Type", "application/json"), data)
        except Exception as e:
            msg = f'{{"error":{{"message":"Bridge error: {e}"}}}}'.encode("utf-8")
            self._send_reply(502, "application/json", msg)

    def _send_reply(self, status: int, content_type: str, data: bytes) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self) -> None:
        self._forward("GET")

    def do_POST(self) -> None:
        self._forward("POST")


def main() -> None:
    parser = argparse.ArgumentParser(description="HTTP -> HTTPS bridge for DKST LLM Chat for Macintosh")
    parser.add_argument("--host", default="0.0.0.0", help="Bind address (default: 0.0.0.0)")
    parser.add_argument("--port", type=int, default=8080, help="Listen port (default: 8080)")
    parser.add_argument("--target", required=True, help="Upstream base URL (e.g. https://api.openai.com)")
    args = parser.parse_args()

    BridgeHandler.target_base = args.target
    server = http.server.ThreadingHTTPServer((args.host, args.port), BridgeHandler)
    print(f"DKST LLM Chat for Macintosh Bridge listening on http://{args.host}:{args.port} -> {args.target}")
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nBridge stopped.")


if __name__ == "__main__":
    main()
