#!/usr/bin/env python3
"""QEMU user-net fixture ONLY. No workstation files served; checks synthetic bytes.
Run in a separate terminal for the guest to open http://10.0.2.2:8765/ .
The throwaway TLS key is created in a tempdir and never included in builds.
"""

from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
import hashlib, ssl, time, threading, subprocess, tempfile
from pathlib import Path

PAYLOAD = bytes(range(256)) * 384 + b"Aster 0.9\n"
PAGE = """<!doctype html><meta charset="utf-8"><title>青邮 · 试验站</title>
<style>body{margin:40px;background:#f1f4f3;color:#102f39;font:17px sans-serif}a,button{display:inline-block;font:inherit;color:#004e64;margin:0 11px 17px 0;text-decoration:none;border:1px solid #3c667b;border-radius:7px;padding:12px 16px}h1{margin:0 0 25px}p{line-height:1.7}input{font:inherit;padding:10px;border:1px solid #358493;border-radius:7px}b{color:#287471}</style>
<h1>青邮  /  桌面网络试验站</h1>
<a href="/package">下载样本</a><a href="/unknown">分块下载</a><a href="/slow">慢速下载</a><a href="/large">超额下载</a><a href="/next">站内链接</a><a href="/jump">跨站跳转</a><a href="https://10.0.2.2:8766/">自签证书</a><a href="/retry">断流</a>
<p><input type="file" id="pick"> <button id="send">上传并校验</button> <b id="out">未选择</b></p>
<input id="text" placeholder="中文输入测试"> <button id="keep">保存到网页存储</button> <b id="result"></b>
<p>网络测试只接收人工选择的演示文件。不会把你的文件写入宿主。<br>Code: Cedar · Cedar · Cedar</p>
<script>
const E=id=>document.getElementById(id);
let t=E('text'),r=E('result'); t.value=localStorage.getItem('memo')||'';r.innerText=t.value?'上次保存：'+t.value:'尚无内容';
E('keep').onclick=()=>{localStorage.setItem('memo',t.value);r.innerText='已保存：'+t.value};
E('pick').onchange=e=>E('out').innerText='选中：'+E('pick').files[0].size+' 字节';
E('send').onclick=async()=>{const f=E('pick').files[0];if(!f)return;E('out').textContent=await (await fetch('/check',{method:'POST',body:f})).text()};</script>""".encode()


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def end(self, payload, mime="text/plain; charset=utf-8"):
        self.send_response(200)
        self.send_header("Content-Type", mime)
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def do_GET(self):
        p = self.path.split("?")[0]
        print(
            "GET",
            p
            if p
            in [
                "/",
                "/next",
                "/jump",
                "/slow",
                "/package",
                "/unknown",
                "/large",
                "/retry",
                "/gate",
                "/attempt",
                "/landing",
                "/fresh",
                "/recalled",
            ]
            else "(other)",
            flush=True,
        )
        if p == "/":
            return self.end(PAGE, "text/html; charset=utf-8")
        if p == "/gate":
            # Self-contained permission test, never served by the system disk.
            # No user activation. A positive result is a real new-tab request,
            # not a Javascript return value. Report a bit, never any page data.
            return self.end(
                """<!doctype html><meta charset=utf-8><title>雨亭</title>
            <style>body{margin:48px;color:#194348;background:#f1f6ef;font:18px sans-serif}</style>
            <h1>雨亭 · 弹窗测试</h1><p id=state>等待测试</p><p id=feedback></p><script>
            let saved=localStorage.getItem('mark')==='A';
            document.getElementById('state').textContent=saved?'已有本页记录':'没有旧记录';
            fetch(saved?'/recalled':'/fresh');
            localStorage.setItem('mark', location.port==='8765'?'A':'B');
            setTimeout(()=>{try{window.open('/landing','_blank')}finally{
              document.getElementById('feedback').textContent='已请求新窗口。';
              fetch('/attempt');}},1300);
            </script>""".encode(),
                "text/html; charset=utf-8",
            )
        if p in ["/fresh", "/recalled", "/attempt"]:
            return self.end(b"fixture")
        if p == "/landing":
            return self.end(
                "<meta charset=utf-8><h1>弹出页 · 在普通浏览器中</h1>".encode(),
                "text/html; charset=utf-8",
            )
        if p == "/next":
            return self.end(
                '<meta charset="utf-8"><h1>同源下一页</h1><a href="/">返回</a>'.encode(), "text/html"
            )
        if p == "/jump":
            self.send_response(302)
            self.send_header("Location", "http://10.0.2.2:8767/next")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if p not in ("/package", "/slow", "/unknown", "/large", "/retry"):
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/octet-stream")
        self.send_header("Content-Disposition", 'attachment; filename="Cedar.bin"')
        n = 220 if p == "/slow" else 1
        if p != "/unknown":
            self.send_header(
                "Content-Length", str(900 * 1024 * 1024 if p == "/large" else len(PAYLOAD) * n)
            )
        else:
            self.send_header("Transfer-Encoding", "chunked")
        self.end_headers()
        if p == "/large":
            # Keep the response alive so the declared size can be checked before EOF.
            self.close_connection = True
            try:
                self.wfile.write(PAYLOAD[:8192])
                self.wfile.flush()
                self.connection.settimeout(13)
                self.connection.recv(1)
                print("large: peer closed", flush=True)
            except TimeoutError:
                print("large: timed out", flush=True)
            except OSError:
                print("large: reset", flush=True)
            return
        if p == "/retry" and not getattr(self.server, "truncated", False):
            self.server.truncated = True
            self.wfile.write(PAYLOAD[:8192])
            self.wfile.flush()
            self.close_connection = True
            print("retry: only 8192 bytes sent", flush=True)
            time.sleep(1.3)
            return
        try:
            for _ in range(n):
                if p == "/unknown":
                    for i in range(0, len(PAYLOAD), 3072):
                        chunk = PAYLOAD[i : i + 3072]
                        self.wfile.write(("%x\r\n" % len(chunk)).encode() + chunk + b"\r\n")
                    self.wfile.write(b"0\r\n\r\n")
                else:
                    self.wfile.write(PAYLOAD)
                if n > 1:
                    time.sleep(0.34)
        except (BrokenPipeError, ConnectionResetError):
            print("stream cancelled", flush=True)

    def do_POST(self):
        n = int(self.headers.get("Content-Length", "0"))
        if self.path != "/check" or n < 1 or n > len(PAYLOAD):
            self.send_error(413)
            return
        data = self.rfile.read(n)
        ok = data == PAYLOAD
        print("POST", n, "bytes", "identical" if ok else "different", flush=True)
        self.end(("字节一致" if ok else "不是约定的样本").encode())


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        cert = str(Path(tmp) / "crt")
        key = str(Path(tmp) / "key")
        subprocess.run(
            [
                "openssl",
                "req",
                "-x509",
                "-newkey",
                "rsa:2048",
                "-keyout",
                key,
                "-out",
                cert,
                "-sha256",
                "-days",
                "1",
                "-nodes",
                "-subj",
                "/CN=10.0.2.2",
                "-addext",
                "subjectAltName=IP:10.0.2.2",
            ],
            check=True,
            stderr=subprocess.DEVNULL,
        )
        servers = [ThreadingHTTPServer(("127.0.0.1", p), Handler) for p in (8765, 8766, 8767)]
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(cert, key)
        servers[1].socket = context.wrap_socket(servers[1].socket, server_side=True)
        for s in servers[1:]:
            threading.Thread(target=s.serve_forever, daemon=True).start()
        print("Test bytes", len(PAYLOAD), hashlib.sha256(PAYLOAD).hexdigest(), flush=True)
        try:
            servers[0].serve_forever()
        except KeyboardInterrupt:
            pass
