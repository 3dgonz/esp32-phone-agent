"""Local 3DGo controller. Python 3.9+. Only mirror capture needs Pillow."""
import argparse
import getpass
import http.client
import ipaddress
import json
import os
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
from urllib.parse import urlencode

BASE = Path.home() / ".3dgo-hid"
CONFIG = BASE / "bridge.json"
NETWORKS = tuple(map(ipaddress.ip_network, ("10.0.0.0/8","172.16.0.0/12","192.168.0.0/16")))


def address(host):
    if host.lower() == "3dgo-hid.local":
        host = socket.gethostbyname(host)
    ip = ipaddress.IPv4Address(host)
    if not any(ip in net for net in NETWORKS):
        raise SystemExit("Use the bridge's home network IPv4 address.")
    return str(ip)


def request(config, command, args):
    # Direct HTTP on a trusted LAN. Never follow redirects or use environment proxies.
    host = address(config["host"])
    query = urlencode(dict(args, token=config["token"]))
    conn = http.client.HTTPConnection(host, timeout=8)
    try:
        conn.request("GET", "/" + command + "?" + query)
        response = conn.getresponse()
        body = response.read(2048).decode("ascii", "replace").strip()
        if response.status == 403:
            raise SystemExit("Token rejected. Run setup again in your own terminal.")
        if response.status != 200:
            raise SystemExit("Bridge request failed. Check USB, firmware and keyboard mode.")
        if command == "status":
            if not body.startswith("hid-bridge ") or "target=" not in body:
                raise SystemExit("Unexpected status. Check the device address.")
            return body.replace(config["token"], "[redacted]")
        if not body.startswith("ok"):
            raise SystemExit("Unexpected reply. Check the screen before continuing.")
        return "OK"
    finally:
        conn.close()


def save(name, data):
    BASE.mkdir(mode=0o700, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=BASE, delete=False) as f:
        f.write(data)
    os.replace(f.name, name)


def setup():
    if not sys.stdin.isatty():
        raise SystemExit("Run setup yourself in an interactive terminal.")
    host = input("Bridge IP or Enter for 3dgo-hid.local: ").strip() or "3dgo-hid.local"
    address(host)
    token = getpass.getpass("Private bridge access token: ").strip()
    if not re.fullmatch("[a-f0-9]{24}", token):
        raise SystemExit("Expected the 24-character access token from the setup page.")
    config = dict(host=host, token=token)
    status = request(config, "status", {})
    save(CONFIG, json.dumps(config).encode())
    print(status)


def capture(args, target):
    if args.source == "adb":
        if target != "android" or args.region:
            raise SystemExit("ADB requires an Android target and no crop.")
        data = subprocess.run(["adb","exec-out","screencap","-p"], check=True,
                              capture_output=True, timeout=12).stdout
        if not data.startswith(b"\x89PNG\r\n\x1a\n"):
            raise SystemExit("No valid ADB image.")
    else:
        if len(args.region) != 4:
            raise SystemExit("Specify the mirrored phone rectangle as left top width height.")
        x,y,w,h = args.region
        if min(w,h) <= 0:
            raise SystemExit("Invalid rectangle.")
        import io
        from PIL import ImageGrab
        img = ImageGrab.grab(bbox=(x,y,x+w,y+h))
        img.thumbnail((720,1560))
        buf = io.BytesIO()
        img.save(buf, "PNG")
        data = buf.getvalue()
    path = BASE / "screen.png"
    save(path, data)
    print(path)


def fraction(value):
    n = float(value)
    if not 0 <= n <= 1:
        raise argparse.ArgumentTypeError("Use a fraction from 0 to 1.")
    return n


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("setup", "status", "home", "back"):
        sub.add_parser(name)
    shot = sub.add_parser("look")
    shot.add_argument("source", choices=("adb", "mirror"))
    shot.add_argument("region", nargs="*", type=int)
    for name, fields in (("tap","x y"), ("point","x y"), ("swipe","x1 y1 x2 y2")):
        action = sub.add_parser(name)
        for field in fields.split():
            action.add_argument(field, type=fraction)
    sub.add_parser("type").add_argument("text")
    args = parser.parse_args()
    cmd = args.command
    if cmd == "setup":
        return setup()
    if not CONFIG.is_file():
        raise SystemExit("Run scripts/bridge.py setup in your own terminal first.")
    config = json.loads(CONFIG.read_text())
    status = request(config, "status", {})
    if cmd == "status":
        return print(status)
    target = next(item[7:] for item in status.split() if item.startswith("target="))
    if cmd == "look":
        return capture(args, target)
    if "usb=ready" not in status.split() or "wifi=joined" not in status.split():
        raise SystemExit("Bridge is not ready. Check USB and Wi-Fi.")
    if cmd == "back" and target != "android":
        raise SystemExit("Back is for Android only.")
    if cmd == "point" and target == "android":
        raise SystemExit("Android has no pointer.")
    if cmd == "type" and ("keyboard=off" in status or not re.fullmatch("[ -~]{1,160}",args.text)):
        raise SystemExit("Enable the keyboard and use 1-160 printable ASCII characters.")
    params = vars(args).copy()
    del params["command"]
    print(request(config, cmd, params))


if __name__ == "__main__":
    try:
        main()
    except (OSError, http.client.HTTPException, subprocess.SubprocessError, ImportError,
            ValueError, KeyError, StopIteration):
        sys.exit("Could not complete the command. Check setup, network and capture tools. Verify the screen before retrying.")
