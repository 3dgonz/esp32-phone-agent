# 3DGo HID Bridge 1.0.4

## First connection

For the quickest start, connect COM to your computer and use the [setup prompt](https://hid.3dgo.co.nz/). The printed QR code opens that guide. The following steps are the optional hotspot method.

1. Power the kit and wait for the flashing red light. Join the **3DGo-HID-xxxx** network using the setup password printed on your kit. Stay connected if the phone warns that this network has no internet.
2. Open **http://192.168.4.1/** in a browser. Copy the access token to a private place for the controller. The setup password and the access token serve different purposes.
3. Enter your 2.4 GHz network name and password, choose the target device, then select **Save and restart**.
4. When the light turns green, reconnect your computer to the same home Wi-Fi. Use **3dgo-hid.local** as the host on networks supporting mDNS. Otherwise look for **3dgo-hid** in your router's client list, or send `STATUS` to the COM port at 115200 baud for the IP address.

| Light | What to do |
| --- | --- |
| Flashing yellow | Connecting or reconnecting. Wait up to 20 seconds. |
| Flashing red | Setup network available. Join it to configure or correct the Wi-Fi details. |
| Steady green | Connected to Wi-Fi. Check USB separately with STATUS. |

If the router goes offline, the bridge keeps the saved settings and retries every 30 seconds while the setup network is idle. Disconnect from the setup network to resume retries. The setup network shuts down when the connection recovers.

Hold BOOT for five seconds while powered to clear the Wi-Fi details and regenerate the access token. The printed setup password remains valid.

## Preparing a kit for sale

Use the factory image at 0x0 on a new YD-ESP32-23 N16R8 board. On first boot the board creates its own setup password. Connect via COM at 115200 baud and send `SETUPKEY` followed by a newline. Print the returned network name and password plus http://192.168.4.1/ on a private label inside the package. Do not print the control token. Confirm the label works and ship in setup mode with no customer or workshop credentials saved.

A full image overwrites the settings and label key. For an existing kit with the same partition layout and active app0, use only the application image at 0x10000. Verify the label after servicing. Some boards need the RGB solder pad connected for the light to work.
