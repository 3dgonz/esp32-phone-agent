"""USB provisioning for 3DGO HID. No remote service receives the form."""
import html
import http.server
import http.client
import json
import os
import re
import secrets
import socket
import subprocess
import sys
import time
import webbrowser
from pathlib import Path
from urllib.parse import parse_qs

import bridge

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    sys.exit("Install pyserial==3.5 in the skill's Python environment first.")

TARGETS = ("iphone", "android", "windows")
TEMPLATE = Path(__file__).with_name("setup.html")
UARTS = {(0x0403, 0x6001), (0x10c4, 0xea60), (0x1a86, 0x7523), (0x1a86, 0x55d4)}


def choose_port(explicit):
    if explicit:
        return explicit
    ports = [p.device.strip() for p in list_ports.comports() if (p.vid, p.pid) in UARTS]
    if len(ports) != 1:
        raise SystemExit("Connect the kit's COM port with a USB data cable. Specify setup --port PORT if needed. Candidates: " + ", ".join(ports))
    return ports[0]


def query(board, command, prefix, timeout=2):
    board.reset_input_buffer()
    board.write((command + "\n").encode())
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = board.readline().decode("utf-8", "replace").strip()
        if line.startswith(prefix):
            return line
    return ""


def status(board):
    line = query(board, "STATUS", "hid-bridge ", 1)
    return dict(re.findall(r"(\w+)=([^ ]+)", line))


def wait_board(board, joined=False):
    deadline = time.monotonic() + (42 if joined else 32)
    while time.monotonic() < deadline:
        info = status(board)
        if info.get("target") in TARGETS and info.get("wifi") in ("setup", "joined"):
            if not joined or (info.get("wifi") == "joined" and info.get("ip") not in (None, "0.0.0.0")):
                return info
        time.sleep(.45)
    raise ValueError("No bridge reply")


def finish(board, info):
    ip = bridge.address(info["ip"])
    value = query(board, "TOKEN", "token ")
    if not re.fullmatch(r"token [0-9a-f]{24}", value):
        raise ValueError("No credential")
    cfg = {"host": ip, "token": value[6:]}
    try:
        if socket.gethostbyname("3dgo-hid.local") == ip:
            cfg["host"] = "3dgo-hid.local"
    except OSError:
        pass
    reply = bridge.request(cfg, "status", {})
    if "wifi=joined" not in reply or "ip="+ip not in reply.split() or "target="+info["target"] not in reply.split():
        raise ValueError("Status mismatch")
    bridge.save(bridge.CONFIG, json.dumps(cfg).encode())
    return ip


def networks():
    # Windows laptops can offer a list. Desktop PCs without Wi-Fi can type the SSID.
    if os.name != "nt":
        return []
    try:
        raw = subprocess.check_output(["netsh","wlan","show","networks"],timeout=5,stderr=subprocess.DEVNULL)
        return list(dict.fromkeys(re.findall(r"(?m)^\s*SSID\s+\d+\s*:\s*([^\r\n]+)",raw.decode("oem","replace"))))
    except (OSError, subprocess.SubprocessError, LookupError):
        return []


def apply(board, data):
    name, password, target = (data.get(k, "") for k in ("ssid","pass","target"))
    if (target not in TARGETS or not 1 <= len(name.encode()) <= 32 or
            (password and not 8 <= len(password.encode()) <= 63) or
            any(ord(c)<32 for c in name+password) or name.startswith(" ") or
            (password or name).endswith(" ")):
        raise ValueError("Unsupported input")
    current = wait_board(board)
    if current["target"] != target:
        if not query(board,"TARGET "+target,"ok target"):
            raise ValueError("Target change failed")
        time.sleep(2)
        if wait_board(board)["target"] != target:
            raise ValueError("Target mismatch")
    if not query(board,"WIFI "+name+"\t"+password,"ok wifi"):
        raise ValueError("Wi-Fi change failed")
    time.sleep(2)
    return finish(board, wait_board(board, True))


def form(board, target):
    nonce = secrets.token_urlsafe(24)
    options = "".join("<option value=\""+html.escape(n,quote=True)+"\"></option>" for n in networks())
    page = TEMPLATE.read_text(encoding="utf8").replace("%%TARGET%%",target).replace("%%OPTIONS%%",options)
    completed = []

    class Handler(http.server.BaseHTTPRequestHandler):
        timeout = 10

        def log_message(self, *args):
            pass

        def reply(self, code, text, mime="text/plain"):
            self.send_response(code)
            self.send_header("Content-Type", mime+"; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Referrer-Policy", "no-referrer")
            self.send_header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; connect-src 'self'; form-action 'self'; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(text.encode())

        def allowed(self):
            return self.headers.get("Host")==host and self.path=="/"+nonce

        def do_GET(self):
            if not self.allowed():
                return self.reply(404,"")
            self.reply(200,page,"text/html")

        def do_POST(self):
            if not self.allowed() or self.headers.get("Origin") != "http://"+host:
                return self.reply(403,"")
            try:
                size=int(self.headers.get("Content-Length","0"))
                if not 0 < size <= 2048:
                    return self.reply(400,"Invalid form")
                fields=parse_qs(self.rfile.read(size).decode(),keep_blank_values=True,max_num_fields=4)
                ip=apply(board,{k:v[0] for k,v in fields.items()})
            except (OSError, ValueError, SystemExit, http.client.HTTPException):
                return self.reply(400,"Check the 2.4 GHz name, password and cable. Use 8–63 bytes for the password or leave blank for open Wi-Fi. If the LED is green, check your computer is on the same trusted LAN and rerun setup.")
            completed.append(ip)
            self.reply(200,ip)

    with http.server.HTTPServer(("127.0.0.1",0),Handler) as server:
        server.timeout=1
        host="127.0.0.1:"+str(server.server_port)
        url="http://"+host+"/"+nonce
        print("Complete setup in your local browser. If it does not open, visit "+url,flush=True)
        webbrowser.open(url)
        deadline=time.monotonic()+600
        while not completed and time.monotonic()<deadline:
            server.handle_request()
    if not completed:
        raise SystemExit("Local setup expired. Run setup again.")
    return completed[0]


def run(port=None, change=False):
    board = serial.Serial(port=None,baudrate=115200,timeout=.25,write_timeout=2)
    board.dtr = board.rts = False
    board.port=choose_port(port)
    with board:
        time.sleep(.6)
        info=wait_board(board)
        if info.get("wifi")=="joined" and not change:
            ip=finish(board,info)
        else:
            ip=form(board,info["target"])
    print("Wi-Fi verified at "+ip+". Access saved locally. You may unplug COM once USB supplies power.")
