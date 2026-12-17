# React + TypeScript + Vite

This template provides a minimal setup to get React working in Vite with HMR and some ESLint rules.

Currently, two official plugins are available:

- [@vitejs/plugin-react](https://github.com/vitejs/vite-plugin-react/blob/main/packages/plugin-react) uses [Oxc](https://oxc.rs)
- [@vitejs/plugin-react-swc](https://github.com/vitejs/vite-plugin-react/blob/main/packages/plugin-react-swc) uses [SWC](https://swc.rs/)

## React Compiler

The React Compiler is not enabled on this template because of its impact on dev & build performances. To add it, see [this documentation](https://react.dev/learn/react-compiler/installation).

## Expanding the ESLint configuration

If you are developing a production application, we recommend updating the configuration to enable type-aware lint rules:

```js
export default defineConfig([
  globalIgnores(['dist']),
  {
    files: ['**/*.{ts,tsx}'],
    extends: [
      // Other configs...

      // Remove tseslint.configs.recommended and replace with this
      tseslint.configs.recommendedTypeChecked,
      // Alternatively, use this for stricter rules
      tseslint.configs.strictTypeChecked,
      // Optionally, add this for stylistic rules
      tseslint.configs.stylisticTypeChecked,

      // Other configs...
    ],
    languageOptions: {
      parserOptions: {
        project: ['./tsconfig.node.json', './tsconfig.app.json'],
        tsconfigRootDir: import.meta.dirname,
      },
      // other options...
    },
  },
])

```

## Wireless Trackpad Gesture Settings

The Gestures page stores named profiles in browser `localStorage` and syncs
the active profile over the existing Trackpad GATT service when compatible
firmware is connected. Older firmware without the additive gesture
characteristics remains usable, but gesture settings stay browser-local.

The extension uses the existing service UUID
`12345678-1234-1234-1234-1234567890ab`:

- `...90ae` is a read/write version-1 gesture configuration characteristic.
- `...90af` is a read/notify hardware-capability characteristic.

Configuration values use the `WT` magic bytes, protocol version, settings
flags and thresholds, followed by up to 32 fixed-size gesture mappings and a
CRC-16/CCITT checksum. Keyboard shortcuts and media controls are sent only to
the identified Windows HID peer by the firmware.

The version-1 header is 11 bytes: magic (`0x57,0x54`), version, flags, swipe
threshold, pinch threshold, little-endian hold duration and double-tap window,
then mapping count. Each 8-byte mapping stores finger count, gesture type,
direction (`0` for non-swipes), action, modifier mask, HID key code, and a
little-endian action parameter. The final two bytes are the little-endian
CRC-16/CCITT value over all preceding bytes. The configuration characteristic
returns a three-byte `[version, result, generation]` write response.

Flag bits 0–7 mean gesture recognition, scrolling, natural scrolling, tap to
click, swipes, taps, holds, and pinches. Action codes 1–2 are keyboard and
consumer-control reports; codes 3–9 respectively toggle scrolling, increase
sensitivity, decrease sensitivity, toggle gesture recognition, toggle natural
scrolling, toggle tap-to-click, and set sensitivity.
Codes 10–12 are left click, right click, and double click.

Long press and hold use the same duration threshold, so only one can be mapped
per finger count. A release mapping runs when the fingers lift after that
threshold; it can be configured independently and is not suppressed by the
gesture cooldown.

The capabilities value is six bytes: protocol version, driver point limit,
observed finger-count bitmask, maximum observed count, active settings flags,
and configuration generation.

The firmware's generic FT5x06 driver can request up to five touch points, but
the fitted controller model is not identified by the project configuration.
The interface therefore marks finger counts as observed only after firmware
reports them; unobserved counts, including five-finger gestures, are
conditional and may not be available on the physical hardware.

## Standalone firmware configuration

Open Serial Monitor at `115200` baud with newline line endings. Send `HELP`
for the command list. The firmware accepts `STATUS`, `GESTURE LIST`, `GESTURE
ACTIONS`, `GESTURE TYPES`, `GESTURE CAPS`, `GESTURE SET`, `GESTURE CUSTOM`,
`GESTURE ENABLE`, `GESTURE DISABLE`, `GESTURE TEST`, `GESTURE DEBUG ON/OFF`,
`GESTURE SAVE/LOAD/RESET`, `SETTINGS LIST`, `SETTINGS SET`, `SETTINGS SAVE`,
and `SETTINGS RESET`.

Examples:

- `GESTURE SET 3 SWIPE_UP TASK_VIEW`
- `GESTURE SET 4 SWIPE_LEFT PREV_TRACK`
- `GESTURE CUSTOM 3 SWIPE_RIGHT CTRL SHIFT R`
- `GESTURE TEST VOLUME_UP`
- `GESTURE DEBUG ON`
- `SETTINGS SET SENSITIVITY 1.6`
- `GESTURE SAVE`

The ESP32 restores valid saved gesture mappings and sensitivity after restart.

You can also install [eslint-plugin-react-x](https://npmx.dev/package/eslint-plugin-react-x) and [eslint-plugin-react-dom](https://npmx.dev/package/eslint-plugin-react-dom) for React-specific lint rules:

```js
// eslint.config.js
import reactX from 'eslint-plugin-react-x'
import reactDom from 'eslint-plugin-react-dom'

export default defineConfig([
  globalIgnores(['dist']),
  {
    files: ['**/*.{ts,tsx}'],
    extends: [
      // Other configs...
      // Enable lint rules for React
      reactX.configs['recommended-typescript'],
      // Enable lint rules for React DOM
      reactDom.configs.recommended,
    ],
    languageOptions: {
      parserOptions: {
        project: ['./tsconfig.node.json', './tsconfig.app.json'],
        tsconfigRootDir: import.meta.dirname,
      },
      // other options...
    },
  },
])

```
