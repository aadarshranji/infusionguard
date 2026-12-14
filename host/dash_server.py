#!/usr/bin/env python3
"""dash_server.py - host-side dashboard for InfusionGuard (Python 3 stdlib only).

The QNX VM (or Linux build) runs `ui_tcp -h <this PC's IP> -p 7070`, which
connects OUT to this server and streams one JSON object per line. The QNX QEMU
image uses a bridged network, so listen on 0.0.0.0 and give the VM the bridge
address of this PC (usually 192.168.122.1).

    python3 host/dash_server.py [--bind 0.0.0.0] [--feed-port 7070] [--http-port 8080]
    then open http://localhost:8080

HTTP endpoints:
    GET  /             dashboard.html
    GET  /api/state    latest snapshot (plus "connected")
    GET  /api/history  last 60 s of flow and pressure samples
    GET  /api/audit    last 50 audit log lines
    POST /api/cmd      body {"cmd":"occlusion"} -> forwarded to ui_tcp
"""
import argparse
import collections
import json
import os
import socket
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
ALLOWED_CMDS = {"occlusion", "air", "stuck", "runaway", "slip", "hang", "resume", "reset", "ack"}


class Hub:
    def __init__(self):
        self.lock = threading.Lock()
        self.latest = None
        self.last_rx = 0.0
        self.history = collections.deque(maxlen=300)   # 60 s at 200 ms
        self.audit = collections.deque(maxlen=50)
        self.conn = None

    def ingest(self, obj):
        with self.lock:
            self.latest = obj
            self.last_rx = time.time()
            p = obj.get("pump", {})
            self.history.append({"t_ms": obj.get("t_ms", 0), "flow": p.get("flow_meas", 0.0),
                                 "pressure": p.get("pressure", 0.0), "estop": p.get("estop", 0)})
            for line in obj.get("audit", []):
                self.audit.append(line)

    def snapshot(self):
        with self.lock:
            s = dict(self.latest) if self.latest else {}
            s.pop("audit", None)
            s["connected"] = self.conn is not None and (time.time() - self.last_rx) < 2.0
            return s

    def send_cmd(self, cmd):
        with self.lock:
            c = self.conn
        if c is None:
            return False
        try:
            c.sendall((json.dumps({"cmd": cmd}, separators=(",", ":")) + "\n").encode())
            return True
        except OSError:
            return False


def feed_server(hub, bind, port):
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((bind, port))
    srv.listen(1)
    print(f"[dash] waiting for ui_tcp on {bind}:{port}", flush=True)
    while True:
        conn, addr = srv.accept()
        print(f"[dash] ui_tcp connected from {addr[0]}", flush=True)
        with hub.lock:
            if hub.conn:
                try:
                    hub.conn.close()
                except OSError:
                    pass
            hub.conn = conn
        buf = b""
        try:
            while True:
                data = conn.recv(65536)
                if not data:
                    break
                buf += data
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    if not line.strip():
                        continue
                    try:
                        hub.ingest(json.loads(line))
                    except ValueError:
                        print("[dash] skipped a malformed line", flush=True)
        except OSError:
            pass
        with hub.lock:
            if hub.conn is conn:
                hub.conn = None
        print("[dash] ui_tcp disconnected", flush=True)


def make_handler(hub):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            pass

        def _json(self, obj, code=200):
            body = json.dumps(obj).encode()
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.path in ("/", "/index.html"):
                with open(os.path.join(HERE, "dashboard.html"), "rb") as f:
                    body = f.read()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/api/state":
                self._json(hub.snapshot())
            elif self.path == "/api/history":
                with hub.lock:
                    self._json(list(hub.history))
            elif self.path == "/api/audit":
                with hub.lock:
                    self._json(list(hub.audit))
            else:
                self._json({"error": "not found"}, 404)

        def do_POST(self):
            if self.path != "/api/cmd":
                return self._json({"error": "not found"}, 404)
            try:
                n = int(self.headers.get("Content-Length", "0"))
                cmd = json.loads(self.rfile.read(n) or b"{}").get("cmd", "")
            except ValueError:
                return self._json({"error": "bad json"}, 400)
            if cmd not in ALLOWED_CMDS:
                return self._json({"error": "unknown cmd", "allowed": sorted(ALLOWED_CMDS)}, 400)
            ok = hub.send_cmd(cmd)
            self._json({"sent": ok, "cmd": cmd}, 200 if ok else 503)

    return Handler


def main():
    ap = argparse.ArgumentParser(description="InfusionGuard host dashboard")
    ap.add_argument("--bind", default="0.0.0.0", help="address to listen on (default 0.0.0.0)")
    ap.add_argument("--feed-port", type=int, default=7070, help="port ui_tcp connects to")
    ap.add_argument("--http-port", type=int, default=8080, help="port for the web page")
    a = ap.parse_args()
    hub = Hub()
    threading.Thread(target=feed_server, args=(hub, a.bind, a.feed_port), daemon=True).start()
    httpd = ThreadingHTTPServer((a.bind, a.http_port), make_handler(hub))
    print(f"[dash] open http://localhost:{a.http_port}", flush=True)
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
