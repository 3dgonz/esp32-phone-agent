#!/usr/bin/env python3
"""Save the phone screen as screen.png.

  python3 tools/look.py          # iPhone: crop the mirror window set in bridge.json
  python3 tools/look.py --full   # iPhone: save the whole display as full.png, to find that window
  python3 tools/look.py --adb    # Android: take the screenshot over adb
"""
import io
import json
import subprocess
import sys

from PIL import Image  # pip install "mss>=10.2" pillow

if "--adb" in sys.argv:
    png = subprocess.run(["adb", "exec-out", "screencap", "-p"], capture_output=True, check=True).stdout
    phone = Image.open(io.BytesIO(png))
else:
    import mss

    with mss.MSS() as capture:
        shot = capture.grab(capture.monitors[1])
    image = Image.frombytes("RGB", shot.size, shot.rgb)
    if "--full" in sys.argv:
        image.save("full.png")
        print(f"full.png {image.width}x{image.height}")
        sys.exit()
    left, top, width, height = json.load(open("bridge.json"))["screen"]
    phone = image.crop((left, top, left + width, top + height))

phone.thumbnail((720, 1560))  # Smaller images cost fewer tokens. Fractions stay the same.
phone.save("screen.png")
print(f"screen.png {phone.width}x{phone.height}")
