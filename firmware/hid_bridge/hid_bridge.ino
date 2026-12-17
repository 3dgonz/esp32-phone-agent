// HID bridge for the YD-ESP32-23 (ESP32-S3 N16R8): one firmware for iPhone, Android and Windows.
// Nothing is compiled in. Wi-Fi, the target device and the access token are saved on the board
// and set from the setup page (the board's own Wi-Fi network) or from the COM port.
// Upload through the COM port. The port marked USB goes to the device being controlled.
// Board options: USB Mode = USB-OTG (TinyUSB), USB CDC On Boot = Disabled.
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <Preferences.h>
#include "USB.h"
#include "tusb.h"
#include "USBHID.h"
#include "USBHIDMouse.h"
#include "USBHIDKeyboard.h"
#include "USBHIDConsumerControl.h"

#if ARDUINO_USB_MODE || ARDUINO_USB_CDC_ON_BOOT
#error Select USB Mode "USB-OTG (TinyUSB)" and USB CDC On Boot "Disabled"
#endif

#define FW_VERSION "1.0.4"
enum Target : uint8_t { IPHONE = 0, ANDROID = 1, WINDOWS = 2 };
static const char* const TARGET_NAMES[] = {"iphone", "android", "windows"};
static const int BOOT_BUTTON = 0;  // Hold for 5 seconds to wipe the saved settings.
static const int STATUS_LED = 48;  // On-board RGB LED (needs the RGB solder pad bridged on some boards).

// A one-finger USB touchscreen in the standard multi-touch format. Android and Windows map
// each touch straight to that spot on the display, like a built-in screen.
static const uint8_t TOUCH_ID = 10;
static const uint8_t touchDescriptor[] = {
  0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, TOUCH_ID,  // Digitizer, Touch Screen, report ID
  0x09, 0x22, 0xA1, 0x02,                              // Finger
  0x09, 0x42, 0x09, 0x32, 0x15, 0x00, 0x25, 0x01,      // Tip Switch, In Range: 1 bit each
  0x75, 0x01, 0x95, 0x02, 0x81, 0x02,
  0x95, 0x06, 0x81, 0x03,                              // 6 bits of padding
  0x09, 0x51, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,  // Contact ID
  0x05, 0x01, 0x09, 0x30, 0x09, 0x31,                  // X and Y, 0 to 32767
  0x16, 0x00, 0x00, 0x26, 0xFF, 0x7F, 0x75, 0x10, 0x95, 0x02, 0x81, 0x02,
  0xC0,
  0x05, 0x0D, 0x09, 0x54, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,  // Contact Count
  0x09, 0x55, 0x25, 0x0A, 0xB1, 0x02,                  // Contact Count Maximum (feature)
  0xC0
};

class TouchScreen : public USBHIDDevice {
  USBHID hid;
public:
  TouchScreen() { hid.addDevice(this, sizeof(touchDescriptor)); }
  void begin() { hid.begin(); }
  uint16_t _onGetDescriptor(uint8_t* buffer) override {
    memcpy(buffer, touchDescriptor, sizeof(touchDescriptor));
    return sizeof(touchDescriptor);
  }
  uint16_t _onGetFeature(uint8_t reportId, uint8_t* buffer, uint16_t len) override {
    if (reportId != TOUCH_ID || len < 1) return 0;
    buffer[0] = 1;  // One finger at most.
    return 1;
  }
  void send(bool down, int16_t x, int16_t y) {
    uint8_t report[7] = {(uint8_t)(down ? 3 : 0), 0, (uint8_t)(x & 0xFF), (uint8_t)(x >> 8), (uint8_t)(y & 0xFF), (uint8_t)(y >> 8), 1};
    hid.SendReport(TOUCH_ID, report, sizeof(report));
  }
};

// USB devices register themselves when they are created, so only the ones the saved target
// needs are created, in setup().
TouchScreen* touch = nullptr;            // Android, Windows
USBHIDAbsoluteMouse* mouse = nullptr;    // iPhone (with AssistiveTouch), Windows
USBHIDConsumerControl* media = nullptr;  // Media keys: Home on Android, on-screen keyboard key on iPhone
USBHIDKeyboard* keyboardDev = nullptr;   // Not created when the keyboard is switched off (KEYBOARD off)
#define keyboard (*keyboardDev)
USBHID hidState;
WebServer server(80);
Preferences prefs;

Target target = IPHONE;
String wifiName, wifiPassword, token;
bool keyboardOn = true;  // off: the board is a pointer only, so the phone keeps its on-screen keyboard
bool setupMode = false;  // true while the board runs its own Wi-Fi network for setup
String setupKey;
char setupName[24];
bool online = false;
uint32_t disconnectedAt, lastAttempt, lastAPAttempt;
bool joined() {
  return WiFi.status() == WL_CONNECTED && uint32_t(WiFi.localIP()) != 0;
}
float pointerX = 0.5f, pointerY = 0.5f;  // where the mouse pointer was last put

int16_t toHid(float f) { return (int16_t)(constrain(f, 0.0f, 1.0f) * 32767); }

void led(uint8_t r, uint8_t g, uint8_t b) { rgbLedWrite(STATUS_LED, r, g, b); }

String newToken() {
  static const char hex[] = "0123456789abcdef";
  String t;
  for (int i = 0; i < 24; i++) t += hex[esp_random() & 15];
  return t;
}

void saveSettings() {
  prefs.putString("ssid", wifiName);
  prefs.putString("pass", wifiPassword);
  prefs.putString("token", token);
  prefs.putUChar("target", target);
  prefs.putBool("kbd", keyboardOn);
}

// ---- Pointer and finger movement -------------------------------------------------------

// Moves the mouse pointer the way a hand does: a slightly curved path that starts slow,
// speeds up and slows down again, instead of jumping straight to the spot.
void glideTo(float x, float y, bool human) {
  x = constrain(x, 0.0f, 1.0f);
  y = constrain(y, 0.0f, 1.0f);
  if (!mouse) return;
  float dx = x - pointerX, dy = y - pointerY, dist = sqrtf(dx * dx + dy * dy);
  if (human && dist > 0.01f) {
    // Control point off to one side of the straight line gives the path its bend.
    float bend = dist * (0.08f + (esp_random() % 100) / 1000.0f) * ((esp_random() & 1) ? 1 : -1);
    float cx = pointerX + dx * 0.5f - dy / dist * bend, cy = pointerY + dy * 0.5f + dx / dist * bend;
    int steps = constrain((int)(dist * 60) + 8, 8, 60);
    for (int i = 1; i < steps; i++) {
      float t = (float)i / steps;
      t = t * t * (3 - 2 * t);  // ease in and out
      float u = 1 - t;
      mouse->move(toHid(u * u * pointerX + 2 * u * t * cx + t * t * x), toHid(u * u * pointerY + 2 * u * t * cy + t * t * y));
      delay(6 + esp_random() % 6);
    }
  }
  mouse->move(toHid(x), toHid(y));
  pointerX = x;
  pointerY = y;
}

void fingerDown(float x, float y, bool human) {
  if (target == IPHONE) {
    glideTo(x, y, human);
    delay(60);  // iOS ignores a new position in the same report as a button change.
    mouse->press();
  } else {
    pointerX = constrain(x, 0.0f, 1.0f);
    pointerY = constrain(y, 0.0f, 1.0f);
    touch->send(true, toHid(pointerX), toHid(pointerY));
  }
}

void fingerMove(float x, float y) {
  pointerX = constrain(x, 0.0f, 1.0f);
  pointerY = constrain(y, 0.0f, 1.0f);
  if (target == IPHONE) mouse->move(toHid(pointerX), toHid(pointerY));
  else touch->send(true, toHid(pointerX), toHid(pointerY));
}

void fingerUp() {
  if (target == IPHONE) mouse->release();
  else touch->send(false, toHid(pointerX), toHid(pointerY));
}

void doTap(float x, float y, int holdMs, bool human) {
  fingerDown(x, y, human);
  delay(holdMs > 0 ? holdMs : (human ? 50 + esp_random() % 50 : 60));
  fingerUp();
}

void doSwipe(float x1, float y1, float x2, float y2, bool human) {
  const int steps = 24;
  float dx = x2 - x1, dy = y2 - y1, dist = sqrtf(dx * dx + dy * dy);
  float bend = human && dist > 0.01f ? dist * 0.04f * ((esp_random() & 1) ? 1 : -1) : 0;
  fingerDown(x1, y1, human);
  for (int i = 1; i <= steps; i++) {
    float t = (float)i / steps;
    if (human) t = t * t * (3 - 2 * t);
    float arc = bend ? sinf(t * PI) * bend : 0;  // a thumb swipes in a shallow arc, not a ruled line
    delay(human ? 10 + esp_random() % 8 : 15);
    fingerMove(x1 + dx * t - (bend ? dy / dist * arc : 0), y1 + dy * t + (bend ? dx / dist * arc : 0));
  }
  delay(60);
  fingerUp();
}

void doHome() {
  if (target == ANDROID || (!keyboardDev && media)) {  // Also the iPhone way while the keyboard is off.
    media->press(CONSUMER_CONTROL_HOME);  // The Home key on media keyboards.
    delay(60);
    media->release();
  } else {
    keyboard.press(KEY_LEFT_GUI);  // iPhone: Cmd+H goes Home. Windows: the Windows key alone.
    if (target == IPHONE) keyboard.press('h');
    delay(60);
    keyboard.releaseAll();
  }
}

// ---- Commands (shared by Wi-Fi and the COM port) ---------------------------------------

String statusLine() {
  String s = "hid-bridge " FW_VERSION " target=";
  s += TARGET_NAMES[target];
  s += " usb=";
  s += hidState.ready() ? "ready" : "not-connected";
  s += setupMode ? " wifi=setup ip=" : joined() ? " wifi=joined ip=" : " wifi=connecting ip=";
  s += (setupMode ? WiFi.softAPIP() : WiFi.localIP()).toString();
  if (joined()) { s += " rssi="; s += WiFi.RSSI(); }
  // USB detail for troubleshooting: connected = a host has seen the board, mounted = the host
  // has set it up, suspended = the host has paused the port (some phones do this when locked).
  s += keyboardOn ? " keyboard=on" : " keyboard=off";
  s += " mounted="; s += tud_mounted() ? 1 : 0;
  s += " suspended="; s += tud_suspended() ? 1 : 0;
  s += " connected="; s += tud_connected() ? 1 : 0;
  return s;
}

// args: values in order. Returns the reply line.
String run(const String& cmd, const String* a, int n, bool human) {
  if (cmd == "status") return statusLine();
  bool needsUsb = cmd == "tap" || cmd == "swipe" || cmd == "type" || cmd == "home" || cmd == "back" || cmd == "point" || cmd == "click" || cmd == "key" || cmd == "media";
  if (needsUsb && !hidState.ready()) return "err usb not connected";
  bool needsKeyboard = cmd == "type" || cmd == "back" || cmd == "key" || (cmd == "home" && !media);
  if (needsKeyboard && !keyboardDev) return "err keyboard is off";
  if (cmd == "media" && n >= 1) {  // Consumer-page usage code, e.g. 184 = Eject, which shows or hides the iPhone on-screen keyboard
    int usage = a[0].toInt();
    if (!media || usage < 1 || usage > 1023) return "err media";
    media->press(usage);
    delay(60);
    media->release();
    return "ok media";
  }
  if (cmd == "tap" && n >= 2) { doTap(a[0].toFloat(), a[1].toFloat(), n >= 3 ? a[2].toInt() : 0, human); return "ok tap"; }
  if (cmd == "swipe" && n >= 4) { doSwipe(a[0].toFloat(), a[1].toFloat(), a[2].toFloat(), a[3].toFloat(), human); return "ok swipe"; }
  if (cmd == "type" && n >= 1) { keyboard.print(a[0]); return "ok type"; }
  if (cmd == "home") { doHome(); return "ok home"; }
  if (cmd == "back") { keyboard.write(KEY_ESC); return "ok back"; }
  if (cmd == "key" && n >= 1) {  // USB keyboard usage code and optional modifier bit mask, e.g. 40 = Enter
    int usage = a[0].toInt(), mods = n >= 2 ? a[1].toInt() : 0;
    if (usage < 4 || usage > 231 || mods < 0 || mods > 255) return "err key";
    KeyReport report = {(uint8_t)mods, 0, {(uint8_t)usage, 0, 0, 0, 0, 0}};
    keyboard.sendReport(&report);
    delay(35);
    keyboard.releaseAll();
    return "ok key";
  }
  if (cmd == "point" || cmd == "click") {
    if (!mouse) return "err no pointer on android";
    if (n < 2) return "err syntax";
    glideTo(a[0].toFloat(), a[1].toFloat(), human);
    if (cmd == "click") {
      delay(human ? 40 + esp_random() % 40 : 25);
      mouse->click(n >= 3 && a[2] == "right" ? MOUSE_RIGHT : MOUSE_LEFT);
    }
    return cmd == "click" ? "ok click" : "ok point";
  }
  return needsUsb ? "err syntax" : "err command";
}

// ---- Wi-Fi commands ------------------------------------------------------------------

struct Route { const char* path; const char* names[4]; };
static const Route ROUTES[] = {
  {"/tap", {"x", "y", "hold", nullptr}}, {"/swipe", {"x1", "y1", "x2", "y2"}}, {"/type", {"text", nullptr, nullptr, nullptr}},
  {"/home", {nullptr, nullptr, nullptr, nullptr}}, {"/back", {nullptr, nullptr, nullptr, nullptr}}, {"/point", {"x", "y", nullptr, nullptr}},
  {"/click", {"x", "y", "button", nullptr}}, {"/key", {"usage", "mods", nullptr, nullptr}}, {"/status", {nullptr, nullptr, nullptr, nullptr}},
  {"/media", {"usage", nullptr, nullptr, nullptr}},
};

void handleCommand() {
  if (token.length() == 0 || server.arg("token") != token) { server.send(403, "text/plain", "err token\n"); return; }
  for (const Route& r : ROUTES) {
    if (server.uri() != r.path) continue;
    String a[4];
    int n = 0;
    while (n < 4 && r.names[n] && server.hasArg(r.names[n])) { a[n] = server.arg(r.names[n]); n++; }
    String line = run(String(r.path + 1), a, n, server.arg("human") != "0");
    Serial.println(line);
    server.send(line.startsWith("err") ? 400 : 200, "text/plain", line + "\n");
    return;
  }
  server.send(404, "text/plain", "err command\n");
}

String htmlEscape(String s) {
  s.replace("&", "&amp;"); s.replace("<", "&lt;"); s.replace(">", "&gt;"); s.replace("\"", "&quot;");
  return s;
}

// The setup page is only served on the board's own network, never on your home Wi-Fi.
bool setupRequest() {
  if (!setupMode || server.client().localIP() != WiFi.softAPIP() ||
      (server.hostHeader() != "192.168.4.1" && server.hostHeader() != "192.168.4.1:80")) {
    server.send(404, "text/plain", "Not found");
    return false;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Frame-Options", "DENY");
  return true;
}

void handleSetupPage() {
  if (!setupRequest()) return;
  String page = F("<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'><title>3DGo HID Bridge setup</title>"
                  "<style>body{font:16px system-ui;margin:24px;max-width:28em}input,select,button{font:inherit;width:100%;padding:10px;margin:6px 0 16px;box-sizing:border-box}code{word-break:break-all}</style>"
                  "<h1>3DGo HID Bridge</h1><p>Copy your access token below before saving. Keep it private.</p>"
                  "<form method=post action=/save><input type=hidden name=check value='");
  page += token;
  page += F("'>"
                  "<label>Wi-Fi name (2.4 GHz)<input name=ssid required maxlength=32 value=\"");
  page += htmlEscape(wifiName);
  page += F("\"></label><label>Wi-Fi password<input name=pass type=password maxlength=63></label><label>Device to control<select name=target>");
  static const char* const labels[] = {"iPhone / iPad", "Android phone or tablet", "Windows PC"};
  for (int i = 0; i < 3; i++) {
    page += "<option value=";
    page += i;
    if (i == target) page += " selected";
    page += ">";
    page += labels[i];
    page += "</option>";
  }
  page += F("</select></label><button>Save and restart</button></form><p>Access token (your computer needs this):<br><code>");
  page += token;
  page += F("</code></p><p>Firmware " FW_VERSION "</p>");
  server.send(200, "text/html", page);
}

void handleSave() {
  if (!setupRequest()) return;
  if (!token.length() || server.arg("check") != token) { server.send(403, "text/plain", "Reload the setup page"); return; }
  size_t len = server.arg("pass").length();
  if (server.arg("ssid").length() > 32 || len > 63 || (len && len < 8) ||
      (server.arg("target") != "0" && server.arg("target") != "1" && server.arg("target") != "2")) {
    server.send(400, "text/plain", "Check Wi-Fi name (1-32 bytes), password (8-63 bytes or blank for open networks) and device.");
    return;
  }
  if (!server.hasArg("ssid") || server.arg("ssid").length() == 0) { server.send(400, "text/plain", "Wi-Fi name is missing\n"); return; }
  wifiName = server.arg("ssid");
  wifiPassword = server.arg("pass");
  target = (Target)constrain(server.arg("target").toInt(), 0, 2);
  saveSettings();
  server.send(200, "text/html", F("<meta name=viewport content='width=device-width,initial-scale=1'><body style='font:16px system-ui;margin:24px'><h1>Saved</h1><p>The board is restarting and joining your Wi-Fi. Green means connected. Rejoin your Wi-Fi and use <b>3dgo-hid.local</b> or find 3dgo-hid on your router. If red flashes, reconnect to the setup network and try again.</p>"));
  delay(800);
  ESP.restart();
}

// ---- COM port ------------------------------------------------------------------------
// One line per command, words separated by spaces. The last value may contain spaces
// (TYPE hello there). WIFI uses a tab between name and password so both may contain spaces.

String serialCommand(String line) {
  line.trim();
  int sp = line.indexOf(' ');
  String cmd = sp < 0 ? line : line.substring(0, sp), rest = sp < 0 ? "" : line.substring(sp + 1);
  cmd.toLowerCase();
  bool human = true;
  if (cmd == "fast") {  // FAST tap 0.5 0.5: the pointer goes straight to the spot, for quick typing on the on-screen keyboard
    human = false;
    sp = rest.indexOf(' ');
    cmd = sp < 0 ? rest : rest.substring(0, sp);
    rest = sp < 0 ? "" : rest.substring(sp + 1);
    cmd.toLowerCase();
  }
  if (cmd == "setupkey") return String(setupName) + " " + setupKey;
  if (cmd == "token") {
    if (rest == "new") { token = newToken(); saveSettings(); }
    return "token " + token;
  }
  if (cmd == "target") {
    for (int i = 0; i < 3; i++)
      if (rest == TARGET_NAMES[i]) { target = (Target)i; saveSettings(); Serial.println("ok target, restarting"); delay(200); ESP.restart(); }
    return "err target: iphone, android or windows";
  }
  if (cmd == "keyboard") {  // KEYBOARD off: pointer only. Some apps hide their text box while a hardware keyboard is attached.
    if (rest != "on" && rest != "off") return String("keyboard ") + (keyboardOn ? "on" : "off");
    keyboardOn = rest == "on";
    saveSettings();
    Serial.println("ok keyboard, restarting");
    delay(200);
    ESP.restart();
  }
  if (cmd == "wifi") {
    int tab = rest.indexOf('\t');
    if (rest.length() == 0) return "err wifi: WIFI <name><tab><password>";
    wifiName = tab < 0 ? rest : rest.substring(0, tab);
    wifiPassword = tab < 0 ? "" : rest.substring(tab + 1);
    saveSettings();
    Serial.println("ok wifi, restarting");
    delay(200);
    ESP.restart();
  }
  if (cmd == "reset") { prefs.clear(); Serial.println("ok reset, restarting"); delay(200); ESP.restart(); }
  String a[4];
  int n = 0, want = cmd == "type" ? 1 : 4;
  while (rest.length() && n < want) {
    int s = n == want - 1 ? -1 : rest.indexOf(' ');
    a[n++] = s < 0 ? rest : rest.substring(0, s);
    rest = s < 0 ? "" : rest.substring(s + 1);
  }
  return run(cmd, a, n, human);
}

void pollSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') { if (line.length()) Serial.println(serialCommand(line)); line = ""; }
    else if (c != '\r' && line.length() < 300) line += c;
  }
}

void pollResetButton() {
  static uint32_t since = 0;
  if (digitalRead(BOOT_BUTTON) == HIGH) { since = 0; return; }
  if (!since) since = millis();
  if (millis() - since > 5000) { led(40, 0, 0); prefs.clear(); Serial.println("settings wiped, restarting"); delay(500); ESP.restart(); }
}

void setup() {
  Serial.begin(115200);  // COM port: logs, setup and commands.
  pinMode(BOOT_BUTTON, INPUT_PULLUP);
  prefs.begin("hidbridge");
  wifiName = prefs.getString("ssid", "");
  wifiPassword = prefs.getString("pass", "");
  token = prefs.getString("token", "");
  target = (Target)constrain((int)prefs.getUChar("target", IPHONE), 0, 2);
  keyboardOn = prefs.getBool("kbd", true);
  if (token.length() == 0) { token = newToken(); prefs.putString("token", token); }

  if (target != IPHONE) { touch = new TouchScreen(); touch->begin(); }
  if (target != ANDROID) { mouse = new USBHIDAbsoluteMouse(); mouse->begin(); }
  if (target != WINDOWS) { media = new USBHIDConsumerControl(); media->begin(); }
  if (keyboardOn) { keyboardDev = new USBHIDKeyboard(); keyboardDev->begin(); }
  USB.productName("3DGo HID Bridge");
  USB.manufacturerName("3DGo");
  // Self powered, with remote wakeup. An iPhone refuses a bus-powered accessory that asks for
  // 500 mA ("accessory uses too much power"), so the board must not describe itself that way.
  USB.usbAttributes(0x80 | 0x40 | 0x20);
  USB.begin();

  // Store the factory label key separately so a BOOT reset keeps the printed label valid.
  Preferences factory;
  factory.begin("hidfactory");
  setupKey = factory.getString("apkey", "");
  if (setupKey.isEmpty()) {
    setupKey = newToken().substring(0, 16);
    if (!factory.putString("apkey", setupKey)) setupKey = "";
  }
  factory.end();
  snprintf(setupName, sizeof(setupName), "3DGo-HID-%04X", (uint16_t)(ESP.getEfuseMac() >> 32));
  WiFi.persistent(false);
  WiFi.setHostname("3dgo-hid");
  WiFi.setAutoReconnect(false);
  WiFi.mode(WIFI_STA);
  if (wifiName.length()) WiFi.begin(wifiName.c_str(), wifiPassword.c_str());
  disconnectedAt = lastAttempt = millis();
  lastAPAttempt = disconnectedAt - 5000;
  server.on("/", HTTP_GET, handleSetupPage);
  server.on("/save", HTTP_POST, handleSave);
  for (const Route& r : ROUTES) server.on(r.path, handleCommand);
  server.begin();
  Serial.println("BOOT " + statusLine());
}

void pollNetwork() {
  const uint32_t now = millis();
  if (joined()) {
    if (!online) {
      if (setupMode) {
        WiFi.softAPdisconnect(true);
        setupMode = false;
      }
      online = true;
      led(0, 30, 0);
      if (MDNS.begin("3dgo-hid")) MDNS.addService("http", "tcp", 80);
      Serial.println(statusLine());
    }
    return;
  }
  if (online) {
    online = false;
    MDNS.end();
    disconnectedAt = now;
    lastAttempt = now - 10000;
    Serial.println("Wi-Fi lost, reconnecting");
  }
  if (!setupMode && (!wifiName.length() || now - disconnectedAt >= 20000) && now - lastAPAttempt >= 5000) {
    lastAPAttempt = now;
    if (setupKey.length() == 16 && WiFi.softAP(setupName, setupKey.c_str())) {
      setupMode = true;
      Serial.printf("SETUP join Wi-Fi \"%s\" and open http://192.168.4.1/\n", setupName);
    } else {
      Serial.println("Setup network failed; check SETUPKEY and flash storage");
    }
  }
  // Avoid interrupting a customer filling out the form with a channel change.
  if (wifiName.length() && now - lastAttempt >= (setupMode ? 30000U : 10000U)
      && (!setupMode || !WiFi.softAPgetStationNum())) {
    lastAttempt = now;
    WiFi.reconnect();
  }
  static int previous = -1;
  int phase = (now / 500) % 2;
  int colour = phase ? 0 : setupMode ? 1 : 2;
  if (colour != previous || now == disconnectedAt) {
    previous = colour;
    led(colour ? 40 : 0, colour == 2 ? 20 : 0, 0);
  }
}

void loop() {
  pollNetwork();
  server.handleClient();
  pollSerial();
  pollResetButton();
  delay(2);
}
