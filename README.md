# ESP32 Phone Agent

Let an AI agent use a real **Android phone or iPhone** through a $20 ESP32-S3 board. The board plugs into the phone's USB-C port and acts as a touchscreen (Android) or a mouse (iPhone), plus a keyboard. Your computer sends it taps, swipes and text over Wi-Fi. There's no root, no jailbreak and no app on the phone.

![How it works: the phone's screen goes to the computer; the AI agent sends commands over Wi-Fi to the ESP32-S3, which taps the phone over USB](docs/how-it-works.svg)

1. **Eyes:** `tools/look.py` saves the phone screen as `screen.png`. It uses ADB on Android, or crops an AirPlay mirror window on iPhone.
2. **Brain:** an AI agent with a vision model looks at the screenshot and picks the next action.
3. **Hands:** `tools/phone.py` sends that action to the board over Wi-Fi, and the board passes it to the phone over USB.

The full write-up, with the reasons behind each choice, is on our blog: [Let an AI agent use your phone with an ESP32-S3](https://3dgo.co.nz/blog/esp32-s3-iphone-ai-agent-usb-hid/).

## Quick setup and agent skill

1. Plug **COM** into the computer with a USB data cable. Open [hid.3dgo.co.nz](https://hid.3dgo.co.nz/) and paste the setup prompt into Codex or Claude Code. The [45-second walkthrough](https://hid.3dgo.co.nz/setup.mp4) shows the process.
2. Use the local browser form to choose your 2.4 GHz network and target. Already connected? The helper skips the form. It reads the IP and token over COM, checks Wi-Fi and saves access in `~/.3dgo-hid/bridge.json`. Use a trusted network because commands use HTTP. Keep passwords and tokens out of chat.
3. Connect **USB** to the target. When it supplies power, unplug COM. Enable AssistiveTouch for iPhone. Mirrored screen capture needs Pillow and a visible phone window, or use authorised Android ADB.

For manual installation, [download the ZIP](https://hid.3dgo.co.nz/3dgo-hid-skill.zip) or copy [skills/3dgo-hid](skills/3dgo-hid) into `~/.agents/skills/` for Codex or `~/.claude/skills/` for Claude Code. From that folder use a Python 3.9+ environment with `pyserial==3.5` and run `python3 scripts/bridge.py setup`. Restart the agent session. Ask `$3dgo-hid` (Codex) or `/3dgo-hid` (Claude Code) to check the connection without sending input.

[Print four cards on A4](https://hid.3dgo.co.nz/3dgo-hid-quick-start-a4.pdf) · [Single card](https://hid.3dgo.co.nz/3dgo-hid-quick-start-single.pdf) · [iPhone guide](https://hid.3dgo.co.nz/3dgo-hid-bridge-iphone-guide.pdf)

## Ready-made kit and the no-compile firmware

`firmware/hid_bridge` supports **iPhone, Android and Windows**. [Download firmware 1.0.4](https://github.com/3dgonz/esp32-phone-agent/releases/tag/v1.0.4). For backup hotspot setup only, read the [firmware 1.0.4 guide](docs/hid-bridge-1.0.4.md). The QR on the new cards opens the online guide.

- Same commands as below, plus `/status`, `/click` (mouse click, iPhone and Windows) and `/key` (one key by USB usage code).
- The pointer follows a slightly curved, eased path like a hand. Add `human=0` to jump straight there.
- `STATUS` also reports the USB state (`mounted`, `suspended`, `connected`), which helps when the phone doesn't respond.
- Every command also works on the COM port, one per line, with no token: `TAP 0.5 0.5`, `TYPE kia ora`, `STATUS`. Setup by cable: `WIFI name<tab>password`, `TARGET iphone|android|windows`, `TOKEN`, `TOKEN NEW`, `RESET`.
- `tools/phone.py` works with it unchanged.

Compile it with the same board options as `phone_bridge`. Status on 16 December 2026: setup, Wi-Fi, token checks and the COM port commands are tested on the YD-ESP32-23. The iPhone path was tested on 16 December 2026 (see Test status). The Android path is the same as the tested `phone_bridge` build. The Windows path has **not yet been tested**.

We sell it flashed and cased as the [ESP32-S3 USB HID Bridge Kit](https://3dgo.co.nz/products/esp32-s3-usb-hid-bridge-kit/). The iPhone guide is in [docs/iphone-guide.html](docs/iphone-guide.html).

## Test status

| | Status |
|---|---|
| **Android** | Tested on 12 December 2026 on a Lenovo Legion Tab (TB323FU), Android 16. Tap, long press, swipe, typing, Home and Back all work. Touches land on the exact pixel sent. |
| **iPhone** | Tested on 16 December 2026 on an iPhone 12 (Lightning to USB adapter) with `hid_bridge` 1.0.1. Tap, long press, swipe, pointer moves, typing and Home all work, over Wi-Fi and the COM port. Back (Esc) does nothing on iOS. Typing needs the iPhone keyboard set to English: with a Chinese keyboard the text waits in the candidate bar. The bridge can wake the screen and swipe up, but it can't get past Face ID or the passcode, so set Auto-Lock to Never. It uses an absolute USB mouse with AssistiveTouch, following [community reports](https://github.com/onehumanbeing/esp32-iphone-agent/issues/98). |

**Why the two builds differ:** in our testing, Android ignored an absolute USB mouse completely, and it treated a plain one-finger digitizer as a touchpad. So the Android build describes the board as a standard multi-touch screen. Android then puts each touch exactly where you send it. Cmd+H didn't go Home on Android either, so the Android build uses the Home key found on media keyboards.

## Hardware

- An **ESP32-S3 board with native USB**. The original ESP32 and the ESP32-C3 can't act as USB devices. We use the [YD-ESP32-23 ESP32-S3 N16R8](https://3dgo.co.nz/products/esp32-s3-n16r8-dual-usb-c-ipex/), which has two USB-C ports:
  - **USB** (native USB) → the phone
  - **COM** (USB-to-serial) → your computer, for flashing and logs
- Optional: a [2.4 GHz FPC antenna](https://3dgo.co.nz/products/fpc-wifi-antenna-5dbi-ipx-50x14/) on the IPEX socket, if the board sits somewhere with weak Wi-Fi.
- A USB-C to USB-C data cable to the phone, and a USB data cable to your computer.

> **Check the port labels before sending any command.** If the two cables are swapped, the board becomes a mouse and keyboard on your *computer*.

## Quick start

### 1. Flash the firmware

```bash
cp firmware/phone_bridge/secrets.example.h firmware/phone_bridge/secrets.h
# Edit secrets.h: 2.4 GHz Wi-Fi name, password and a long random token.
# In phone_bridge.ino, set PHONE_ANDROID to 1 for Android or 0 for iPhone.

cd firmware
arduino-cli core install esp32:esp32
arduino-cli compile -b esp32:esp32:esp32s3:USBMode=default,CDCOnBoot=default,FlashSize=16M,PSRAM=opi phone_bridge
arduino-cli upload -p /dev/cu.usbserial-XXXX -b esp32:esp32:esp32s3:USBMode=default,CDCOnBoot=default,FlashSize=16M,PSRAM=opi phone_bridge
```

Built and tested with arduino-cli and ESP32 Arduino core 3.3.12. In the Arduino IDE, choose **ESP32S3 Dev Module**, with **USB Mode: USB-OTG (TinyUSB)**, **Flash Size: 16MB** and **PSRAM: OPI PSRAM**. The serial log at 115200 baud prints the board's IP address:

```
BOOT phone-bridge android=1 ip=192.168.1.50 rssi=-28
```

### 2. Set up the phone

**Android**
1. Plug the board's USB port into the phone.
2. Turn on **Developer options > Wireless debugging**, then pair with `adb pair` and connect with `adb connect`. This is only for screenshots; all taps come from the board.

**iPhone**
1. Turn on **Settings > Accessibility > Touch > AssistiveTouch**.
2. Plug the board's USB port into the phone.
3. Mirror the screen to your computer with AirPlay: **AirPlay Receiver** on a Mac, or [UxPlay](https://github.com/FDH2/UxPlay) on Windows or Linux.

### 3. Try it

```bash
pip install -r requirements.txt
cp bridge.example.json bridge.json   # set host and token; "screen" is for iPhone only

python3 tools/look.py --adb          # Android screenshot -> screen.png
python3 tools/phone.py tap 0.5 0.5   # tap the middle of the screen
python3 tools/phone.py swipe 0.5 0.75 0.5 0.25
python3 tools/phone.py type "kia ora"
python3 tools/phone.py home
python3 tools/phone.py back          # Android only
```

Positions are fractions of the screenshot: `0,0` is top-left and `1,1` is bottom-right. A third number on `tap` holds it down for that many milliseconds, which makes it a long press. For iPhone, run `python3 tools/look.py --full` once and put the mirror window's left, top, width and height into `screen` in `bridge.json`.

## Firmware commands

All commands are HTTP GET requests to the board and need `token=...`.

| Path | Parameters | Action |
|---|---|---|
| `/tap` | `x`, `y`, optional `hold` (ms) | Tap or long press |
| `/swipe` | `x1`, `y1`, `x2`, `y2` | Drag from one point to another |
| `/type` | `text` | Type ASCII text (US layout) |
| `/home` | | Home key (Android) or Cmd+H (iPhone) |
| `/back` | | Esc, which goes back on Android |
| `/point` | `x`, `y` | iPhone only: move the pointer without tapping |

Positions are fractions from 0 to 1. A request with the wrong token gets `403`.

## Run it with an AI agent

This folder is ready for [OpenCode](https://opencode.ai/):
- `opencode.json` picks DeepSeek V4.1 Flash on the OpenCode Go plan. That model reads images and is cheap for long look-tap-look loops.
- `AGENTS.md` tells the agent how to work the loop, and what it must never do without asking.

Any agent that can run commands and read images will work, for example Claude Code or Codex.

```bash
opencode
> Open X, scroll the Following tab for 5 minutes and write the 10 most interesting posts to notes.md. Don't like or reply to anything.
```

Screenshots go to whichever model provider you use, so keep private apps out of it.

## Limits and safety

- Portrait only. Landscape needs the positions rotated.
- Typing is ASCII with a US keyboard layout.
- iOS hides passcode screens, Apple Pay and protected video from mirroring. Some Android apps block screenshots.
- Many apps ban automated use. Only use your own accounts, go slowly, and keep tasks read-only unless you've checked the app's terms.
- Keep the board on your own network and never expose it to the internet. Anyone with the token can tap your phone.
- Watch the first runs, and don't point it at banking or anything you can't undo.

## Related projects

- [esp32-iphone-agent](https://github.com/onehumanbeing/esp32-iphone-agent): iPhone-only. The AirPlay receiver runs on the board and the agent runs in a phone app.
- [Mirroir](https://github.com/jfarcand/iphone-mirroir-mcp): controls an iPhone through macOS iPhone Mirroring, with no extra hardware.

## Licence

MIT. See [LICENSE](LICENSE). Made by [3DGo](https://3dgo.co.nz) in Auckland, New Zealand.
