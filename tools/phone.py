#!/usr/bin/env python3
"""Send one command to the ESP32 phone touch bridge over Wi-Fi.

Positions are fractions of screen.png: x from 0 (left) to 1 (right), y from 0 (top) to 1 (bottom).
  python3 tools/phone.py tap 0.5 0.82
  python3 tools/phone.py tap 0.5 0.82 800        # long press, in milliseconds
  python3 tools/phone.py swipe 0.5 0.75 0.5 0.25 # scroll down the page
  python3 tools/phone.py type "kia ora"
  python3 tools/phone.py home
  python3 tools/phone.py back                    # Android only: the Back key
  python3 tools/phone.py point 0.5 0.5           # iPhone only: move the pointer without tapping
"""
import json
import sys
import urllib.parse
import urllib.request

config = json.load(open("bridge.json"))
command, args = sys.argv[1], sys.argv[2:]
names = {"tap": ["x", "y", "hold"], "point": ["x", "y"], "swipe": ["x1", "y1", "x2", "y2"], "type": ["text"], "home": [], "back": []}
params = dict(zip(names[command], args))
params["token"] = config["token"]
url = f"http://{config['host']}/{command}?{urllib.parse.urlencode(params)}"
with urllib.request.urlopen(url, timeout=10) as response:
    print(response.read().decode().strip())
