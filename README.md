# Wireless ESP32 Trackpad

External Bluetooth HID trackpad for Windows with a React/TypeScript/Vite Web Bluetooth companion.

## Current status

Core wireless firmware and companion integration are working and physically tested. **The UI is not final, and the companion software requires comprehensive QA, especially configuration management.** This is a working prototype, not a release.

## Available features

| Input | Default behavior |
| --- | --- |
| One-finger movement | Cursor movement |
| Single tap | Left click |
| Double tap / double tap and drag | Double-click / dragging |
| Two-finger tap | Right click |
| Two-finger vertical / horizontal movement | Scrolling |
| Pinch in / out | Zoom out / in |

Supported configuration options include one- and two-finger tap, double tap, directional swipe, long press, hold, release and pinch (where compatible). Action options include mouse clicks, Windows shortcuts (screenshot, Task View, desktop switching), media controls, zoom, custom keyboard shortcuts, sensitivity and scrolling controls, and disabling mappings. Not all combinations have been individually validated.

The companion provides connection controls, automatic reconnection, pointer sensitivity, scrolling preferences, gesture profiles, custom shortcuts, recognition thresholds and explicit Save Changes with configuration readback. Profiles are browser-local drafts. The active device configuration persists independently of the browser.

In-app connection/error feedback and save feedback are implemented; the latest save feedback needs verification. Windows/browser connection notifications are not confirmed. Battery display is placeholder data.

## Setup
- Firmware: `firmware/sketch_bluetooth/sketch_bluetooth.ino`. Compile and upload using Arduino IDE with the ESP32 board and the project's LovyanGFX, NimBLE-Arduino and modified HijelHID_BLEMouse libraries.
- The modified HID library must support keyboard and consumer reports and register read-only characteristic `12345678-1234-1234-1234-1234567890B0` in the custom service before server start. The modified library is being packaged at `firmware/libraries/HijelHID_BLEMouse/`. Once committed, copy that complete folder into the Arduino sketchbook `libraries` directory (back up any existing installation first). Restart Arduino IDE and verify that the compiler selects the patched library. Do not substitute the unmodified upstream release.
- Pair ESP32_Trackpad in Windows Bluetooth settings. If Windows caches an older HID descriptor or GATT layout after a firmware change, remove the pairing and pair again.
- In `trial/frontend`, run `npm install`, `npm run build`, `npm run lint`, and `npm run dev -- --port 5173 --strictPort`. Open http://localhost:5173/ in Chrome. The tested Chrome setup required the experimental Web Bluetooth new permissions backend flag. Browser permissions are origin-specific.
- Windows HID and companion GATT are separate connections. Cursor operation does not require the website.

## Configuration
Default mappings: one-finger tap left click, two-finger tap right click, two-finger pinch in Ctrl+minus, pinch out Ctrl+equals. Double tap, double-tap dragging, vertical/horizontal scrolling and adjustable sensitivity are supported. Three or more fingers are intentionally unsupported. Natural scrolling defaults to on.

The companion reads the current device configuration on connection and reconnect. Browser profiles are local drafts; Save Changes transfers the active profile and checks the live readback. The firmware stores configuration in NVS. Pointer sensitivity is updated separately. Serial Monitor: 115200 baud, newline; commands include HELP, STATUS, SETTINGS LIST, GESTURE LIST, GESTURE CAPS, GESTURE RESET, GESTURE SAVE and GESTURE DEBUG OFF.

Custom service UUID: `12345678-1234-1234-1234-1234567890AB`. Characteristics share the prefix: AC status, AD sensitivity, AE gesture write/ack, AF capabilities, B0 configuration readback.

## Integration QA checklist

- [ ] Latest frontend build and lint; verify save success/error feedback.
- [ ] Test every supported action and compatible gesture combination, including custom shortcuts and threshold boundaries.
- [ ] Test profile creation, editing, duplication, deletion, switching and restoring defaults.
- [ ] Verify firmware/UI default consistency, readback accuracy, multiple changes, restart persistence and invalid/conflicting configurations.
- [ ] Test disconnect during save, recovery, reconnect, live capability reporting and browser/system notifications.
- [ ] Complete UI design and usability checks without regressing Bluetooth or configuration behavior.
- [ ] Integrate physical buttons and actual battery reporting; test runtime, range, latency and long-duration operation.

Use the separate `test` branch for integration testing; review branch differences and resolve conflicts before merging. Keep `main` unchanged until integrated QA passes. Verify compilation using the packaged Arduino library before final release.

## Validation and outstanding hardware
User hardware tests passed cursor movement, tap, double tap, double-tap drag, two-finger right click, scrolling, pinch zoom, customized gesture persistence after restart, default restoration and power-bank operation. Companion automatic reconnect and configuration readback were tested. Capability notification delivery and live counters may be incomplete.

Physical button polling is intentionally disabled (`PHYSICAL_BUTTONS_ENABLED = false`) until hardware installation. GPIO35 left button needs an external 10 kΩ pull-up to 3.3 V; GPIO13 right button uses internal pull-up. Both switches connect to GND when pressed. Enable polling only after wiring and test click, hold, drag, simultaneous buttons and reconnect. Actual battery measurement/reporting remains pending; a regulated USB power bank does not expose its remaining charge to the ESP32. Do not treat placeholder battery values as measured data.

The USB prototype is separate and unchanged.

## Third-party libraries and credits

- [HijelHID_BLEMouse](https://github.com/HijelHub/HijelHID_BLEMouse) — Hijel, upstream version 0.1.0, Apache License 2.0. The project uses a modified copy with keyboard and consumer HID reports, companion GATT integration and configuration readback. Original copyright, license and attribution must be retained; project modifications are not part of the upstream release.
- [NimBLE-Arduino](https://github.com/h2zero/NimBLE-Arduino) — Bluetooth Low Energy stack by h2zero and contributors. HijelHID_BLEMouse declares support for NimBLE-Arduino 2.3.8 or later.
- [LovyanGFX](https://github.com/lovyan03/LovyanGFX) — display and touchscreen library by lovyan03 and contributors.

Third-party libraries remain subject to their respective upstream licenses. The packaged HID library retains its original LICENSE and README. Compilation from the packaged copy remains to be verified.
