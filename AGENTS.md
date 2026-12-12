# Phone agent

You use a real phone through an ESP32 touch bridge.

## Loop
1. Run `python3 tools/look.py --adb` (Android) or `python3 tools/look.py` (iPhone), then read `screen.png`.
2. Pick ONE action. Positions are fractions of screen.png: x 0 = left, 1 = right; y 0 = top, 1 = bottom.
3. Run it with `python3 tools/phone.py tap|swipe|type|home|back ...`.
4. Look again and check it worked before the next action. After 3 failed tries, stop and tell me.

## Rules
- Only open the apps named in the task.
- Never send, post, like, follow, buy, delete or change a setting unless the task says so. If unsure, ask.
- Stop and ask me if you see a login, payment, passcode or anything unexpected.
- Write what you find to notes.md.
