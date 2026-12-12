// Phone touch bridge for the YD-ESP32-23 (ESP32-S3 N16R8), for iPhone or Android.
// Commands arrive over Wi-Fi; the board passes them to the phone as USB input.
// Upload through the COM port. The port marked USB goes to the phone.
#include <WiFi.h>
#include <WebServer.h>
#include "USB.h"
#include "USBHID.h"
#include "USBHIDMouse.h"
#include "USBHIDKeyboard.h"
#include "USBHIDConsumerControl.h"
#include "secrets.h"  // WIFI_SSID, WIFI_PASSWORD and BRIDGE_TOKEN. Keep this file out of Git.

// 0 = iPhone: an absolute mouse, which needs AssistiveTouch turned on.
// 1 = Android: a touchscreen, so taps land exactly where you send them.
#define PHONE_ANDROID 1

// A one-finger USB touchscreen in the standard multi-touch format, so Android maps
// each touch straight to that spot on the display, like the built-in screen.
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

#if PHONE_ANDROID
TouchScreen touch;
USBHIDConsumerControl media;
#else
USBHIDAbsoluteMouse mouse;
#endif
USBHIDKeyboard keyboard;
WebServer server(80);
int16_t lastX = 0, lastY = 0;

// The computer sends positions as fractions of the phone screen: 0 is left/top, 1 is right/bottom.
int16_t toHid(float f) { return (int16_t)(constrain(f, 0.0f, 1.0f) * 32767); }

void fingerDown(float x, float y) {
  lastX = toHid(x);
  lastY = toHid(y);
#if PHONE_ANDROID
  touch.send(true, lastX, lastY);
#else
  mouse.move(lastX, lastY);
  delay(60);  // iOS ignores a new position in the same report as a button change.
  mouse.press();
#endif
}

void fingerMove(float x, float y) {
  lastX = toHid(x);
  lastY = toHid(y);
#if PHONE_ANDROID
  touch.send(true, lastX, lastY);
#else
  mouse.move(lastX, lastY);
#endif
}

void fingerUp() {
#if PHONE_ANDROID
  touch.send(false, lastX, lastY);
#else
  mouse.release();
#endif
}

bool allowed() {
  if (server.arg("token") == BRIDGE_TOKEN) return true;
  server.send(403, "text/plain", "err token\n");
  return false;
}

void reply(const String& line) {
  Serial.println(line);  // Also logged on the COM port.
  server.send(200, "text/plain", line + "\n");
}

void handlePoint() {  // iPhone only: move the pointer without tapping. Android has no pointer.
  if (!allowed()) return;
#if !PHONE_ANDROID
  mouse.move(toHid(server.arg("x").toFloat()), toHid(server.arg("y").toFloat()));
#endif
  reply("ok point");
}

void handleTap() {
  if (!allowed()) return;
  fingerDown(server.arg("x").toFloat(), server.arg("y").toFloat());
  delay(server.hasArg("hold") ? server.arg("hold").toInt() : 60);  // hold=800 for a long press
  fingerUp();
  reply("ok tap");
}

void handleSwipe() {
  if (!allowed()) return;
  float x1 = server.arg("x1").toFloat(), y1 = server.arg("y1").toFloat();
  float x2 = server.arg("x2").toFloat(), y2 = server.arg("y2").toFloat();
  const int steps = 20;
  fingerDown(x1, y1);
  for (int i = 1; i <= steps; i++) {
    delay(15);
    fingerMove(x1 + (x2 - x1) * i / steps, y1 + (y2 - y1) * i / steps);
  }
  delay(60);
  fingerUp();
  reply("ok swipe");
}

void handleType() {  // Types ASCII text into the focused field, using a US keyboard layout.
  if (!allowed()) return;
  keyboard.print(server.arg("text"));
  reply("ok type");
}

void handleHome() {
  if (!allowed()) return;
#if PHONE_ANDROID
  media.press(CONSUMER_CONTROL_HOME);  // The Home key on media keyboards.
  delay(60);
  media.release();
#else
  keyboard.press(KEY_LEFT_GUI);  // Cmd+H. If iOS ignores it, use the AssistiveTouch menu.
  keyboard.press('h');
  delay(60);
  keyboard.releaseAll();
#endif
  reply("ok home");
}

void handleBack() {  // Esc goes back on Android.
  if (!allowed()) return;
  keyboard.write(KEY_ESC);
  reply("ok back");
}

void setup() {
  Serial.begin(115200);  // COM port (FT232R), for logs while the USB port is busy with the phone.
#if PHONE_ANDROID
  touch.begin();
  media.begin();
#else
  mouse.begin();
#endif
  keyboard.begin();
  USB.begin();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) delay(250);
  Serial.printf("BOOT phone-bridge android=%d ip=%s rssi=%d\n", PHONE_ANDROID, WiFi.localIP().toString().c_str(), WiFi.RSSI());

  server.on("/point", handlePoint);
  server.on("/tap", handleTap);
  server.on("/swipe", handleSwipe);
  server.on("/type", handleType);
  server.on("/home", handleHome);
  server.on("/back", handleBack);
  server.begin();
}

void loop() {
  server.handleClient();
}
