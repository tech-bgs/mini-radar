#!/usr/bin/env python3
"""레이더 게임 맥북 화면.
브라우저: http://localhost:3005
스틱이 보내는 주소: http://<맥북 주소>:3005/radar?t=x,y,속도;x,y,속도
  x, y 는 밀리미터 (x 왼쪽이 -, y 는 센서에서 앞으로), 속도는 cm/s. 아무도 없으면 t= 비워서 보냄."""
import json, os, queue, re, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

PORT = 3005
HERE = os.path.dirname(os.path.abspath(__file__))
listeners, lock = set(), threading.Lock()


def parse(text):
    out = []
    for part in text.split(";")[:3]:
        if not part:
            continue
        x, y, v = (max(-10000.0, min(10000.0, float(n))) for n in part.split(","))
        if not (x == x and y == y and v == v):
            raise ValueError("nan")
        if x or y:
            out.append({"x": x / 1000, "y": y / 1000, "v": v})
    return out


class Handler(BaseHTTPRequestHandler):
    def reply(self, code, body=b"", kind="text/plain; charset=utf-8"):
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        u = urlparse(self.path)
        if u.path == "/":
            with open(os.path.join(HERE, "index.html"), "rb") as f:
                self.reply(200, f.read(), "text/html; charset=utf-8")
        elif re.fullmatch(r"/voice/(?:[LRC][0-6]|win)\.m4a", u.path):
            path = os.path.join(HERE, u.path[1:])
            if not os.path.isfile(path):  # 음성 파일이 없으면 화면이 컴퓨터 목소리로 읽는다
                self.reply(404); return
            with open(path, "rb") as f:
                self.reply(200, f.read(), "audio/mp4")
        elif u.path == "/radar":
            try:
                targets = parse(parse_qs(u.query).get("t", [""])[0])
            except ValueError:
                self.reply(400, b"bad"); return
            msg = json.dumps(targets)
            with lock:
                for q in listeners:
                    if q.full():
                        try: q.get_nowait()
                        except queue.Empty: pass
                    q.put_nowait(msg)
            self.reply(200, b"ok")
        elif u.path == "/events":
            q = queue.Queue(maxsize=5)
            with lock:
                listeners.add(q)
            try:
                self.send_response(200)
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(b": hi\n\n"); self.wfile.flush()
                while True:
                    try: line = f"data: {q.get(timeout=10)}\n\n"
                    except queue.Empty: line = ": hi\n\n"
                    self.wfile.write(line.encode()); self.wfile.flush()
            except OSError:
                pass
            finally:
                with lock:
                    listeners.discard(q)
        else:
            self.reply(404)

    def log_message(self, *a):
        pass


if __name__ == "__main__":
    ThreadingHTTPServer.daemon_threads = True
    print(f"radar on http://localhost:{PORT}", flush=True)
    ThreadingHTTPServer(("0.0.0.0", PORT), Handler).serve_forever()
