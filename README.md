# Wireless ESP32 Trackpad

External Bluetooth HID trackpad for Windows with a React/TypeScript/Vite Web Bluetooth companion.

## Setup
- Firmware: `firmware/sketch_bluetooth/sketch_bluetooth.ino`. Compile and upload using Arduino IDE with the ESP32 board and the project's LovyanGFX, NimBLE-Arduino and modified HijelHID_BLEMouse libraries.
- The modified HID library must support keyboard and consumer reports and register read-only characteristic `12345678-1234-1234-1234-1234567890B0` in the custom service before server start. The installed library is outside this repository; retain its patched copy.
- Pair ESP32_Trackpad in Windows Bluetooth settings. If Windows caches an older HID descriptor or GATT layout after a firmware change, remove the pairing and pair again.
- In `trial/frontend`, run `npm install`, `npm run build`, `npm run lint`, and `npm run dev -- --port 5173 --strictPort`. Open http://localhost:5173/ in Chrome. The tested Chrome setup required the experimental Web Bluetooth new permissions backend flag. Browser permissions are origin-specific.
- Windows HID and companion GATT are separate connections. Cursor operation does not require the website.

## Configuration
Default mappings: one-finger tap left click, two-finger tap right click, two-finger pinch in Ctrl+minus, pinch out Ctrl+equals. Double tap, double-tap dragging, vertical/horizontal scrolling and adjustable sensitivity are supported. Three or more fingers are intentionally unsupported. Natural scrolling defaults to on.

The companion reads the current device configuration on connection and reconnect. Browser profiles are local drafts; Save Changes transfers the active profile and checks the live readback. The firmware stores configuration in NVS. Pointer sensitivity is updated separately. Serial Monitor: 115200 baud, newline; commands include HELP, STATUS, SETTINGS LIST, GESTURE LIST, GESTURE CAPS, GESTURE RESET, GESTURE SAVE and GESTURE DEBUG OFF.

Custom service UUID: `12345678-1234-1234-1234-1234567890AB`. Characteristics share the prefix: AC status, AD sensitivity, AE gesture write/ack, AF capabilities, B0 configuration readback.

## Validation and outstanding hardware
User hardware tests passed cursor movement, tap, double tap, double-tap drag, two-finger right click, scrolling, pinch zoom, customized gesture persistence after restart, default restoration and power-bank operation. Companion automatic reconnect and configuration readback were tested. Capability notification delivery and live counters may be incomplete.

Physical button polling is intentionally disabled (`PHYSICAL_BUTTONS_ENABLED = false`) until hardware installation. GPIO35 left button needs an external 10 kΩ pull-up to 3.3 V; GPIO13 right button uses internal pull-up. Both switches connect to GND when pressed. Enable polling only after wiring and test click, hold, drag, simultaneous buttons and reconnect. Actual battery measurement/reporting remains pending; a regulated USB power bank does not expose its remaining charge to the ESP32. Do not treat placeholder battery values as measured data.

The USB prototype is separate and unchanged.
