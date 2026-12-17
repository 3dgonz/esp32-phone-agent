"""Local 3DGo controller. Python 3.9+. Only mirror capture needs Pillow."""
import argparse
import getpass
import http.client
import ipaddress
import json
import secrets
import time
import hmac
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


def exchange(host, path, data=None, headers=None):
    conn = http.client.HTTPConnection(address(host), timeout=1.5)
    try:
        conn.request("GET" if data is None else "POST", path, data, headers or {})
        reply = conn.getresponse()
        return reply.status, reply.read(128).decode("ascii", "replace").strip()
    except (OSError, http.client.HTTPException):
        return 0, ""
    finally:
        conn.close()


def discover():
    hosts = set()
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
        sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        for _ in range(2):
            try:
                sock.sendto(b"3DGO-FIND-HID", ("255.255.255.255", 39417))
            except OSError:
                break
            deadline = time.monotonic() + .65
            while time.monotonic() < deadline:
                sock.settimeout(max(.01, deadline - time.monotonic()))
                try:
                    data, (host, port) = sock.recvfrom(128)
                except socket.timeout:
                    break
                if (port == 39417 and re.fullmatch(rb"3DGo-HID-[A-F0-9]{4}", data)
                        and any(ipaddress.ip_address(host) in net for net in NETWORKS)):
                    hosts.add(host)
    if not hosts:
        try:
            hosts.add(address("3dgo-hid.local"))
        except (OSError, ValueError, SystemExit):
            pass
    return sorted(hosts)


def matches(config, host):
    nonce = secrets.token_hex(12)
    code, reply = exchange(host, "/identity?nonce=" + nonce)
    proof = hmac.new(config["token"].encode(), nonce.encode(), "sha256").hexdigest()
    return code == 200 and hmac.compare_digest(reply, config["device"] + " " + proof)


def locate(config):
    if matches(config, config["host"]):
        return
    for host in discover():
        if matches(config, host):
            config["host"] = host
            save(CONFIG, json.dumps(config).encode())
            return
    raise SystemExit("Paired bridge not found. Check the green light and same network. Pair again if reset.")


def pair(suffix):
    choices = []
    for host in discover():
        code, name = exchange(host, "/identity")
        if code == 200 and re.fullmatch(r"3DGo-HID-[A-F0-9]{4}", name):
            if not suffix or name.endswith("-" + suffix.upper()):
                choices.append((host, name))
    if not choices:
        raise SystemExit("No bridge found. Check firmware 1.0.5-dev or later, green light and same LAN. Check guest isolation and local network permissions.")
    if len(choices) > 1:
        raise SystemExit("Multiple bridges. Run pair with the last four characters of the hotspot name: "
                         + ", ".join(name for _, name in choices))
    host, name = choices[0]
    config = dict(host=host, device=name, token=secrets.token_hex(12))
    code, _ = exchange(host, "/pair", urlencode({"key": config["token"]}),
                       {"Content-Type": "application/x-www-form-urlencoded", "X-3DGO-Pair": name})
    if code != 202:
        raise SystemExit("Pairing did not start. Do not press BOOT. Wait for green and try again.")
    print("Found " + name + ". While flashing blue, briefly press BOOT once within 60 seconds. Do not hold.", flush=True)
    deadline = time.monotonic() + 60
    while time.monotonic() < deadline:
        time.sleep(.8)
        if matches(config, host):
            status = request(config, "status", {})
            save(CONFIG, json.dumps(config).encode())
            print("Paired " + name + ". " + status)
            return
    raise SystemExit("Pairing timed out. Run pair again when the LED is green.")


def manual():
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
    usb = sub.add_parser("setup")
    usb.add_argument("--port")
    usb.add_argument("--change-wifi", action="store_true")
    for name in ("manual", "status", "home", "back"):
        sub.add_parser(name)
    sub.add_parser("pair").add_argument("suffix", nargs="?")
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
    if cmd == "pair":
        return pair(args.suffix)
    if cmd == "setup":
        import usb_setup
        return usb_setup.run(args.port, args.change_wifi)
    if cmd == "manual":
        return manual()
    if not CONFIG.is_file():
        raise SystemExit("Connect COM and run scripts/bridge.py setup first.")
    config = json.loads(CONFIG.read_text())
    if "device" in config:
        locate(config)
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
