import sys
import time
import serial
import serial.tools.list_ports
from pynput.mouse import Button, Controller

# Set to your port (e.g., "COM3" or "/dev/ttyUSB0"), or None to auto-detect
SERIAL_PORT = "COM6"
BAUD_RATE = 115200


def find_serial_port() -> str:
    if SERIAL_PORT:
        return SERIAL_PORT
    ports = list(serial.tools.list_ports.comports())
    for p in ports:
        desc = (p.description or "").lower()
        if any(k in desc for k in ("usb", "cp210", "ch340", "ch910", "uart", "serial")):
            return p.device
    if ports:
        return ports[0].device
    raise RuntimeError("No serial ports found. Plug in the board or set SERIAL_PORT manually.")


def main() -> None:
    mouse = Controller()
    port = find_serial_port()
    print(f"Connecting to {port} at {BAUD_RATE} baud...")

    with serial.Serial(port, BAUD_RATE, timeout=0.1) as ser:
        time.sleep(0.2)
        ser.reset_input_buffer()
        print("Trackpad active. Press Ctrl+C to quit.")

        try:
            while True:
                raw = ser.readline()
                if not raw:
                    continue

                line = raw.decode("utf-8", errors="ignore").strip()
                if not line:
                    continue

                parts = line.split(",")
                cmd = parts[0]

                try:
                    if cmd == "M" and len(parts) == 3:
                        mouse.move(int(parts[1]), int(parts[2]))

                    elif cmd == "S" and len(parts) == 3:
                        mouse.scroll(int(parts[1]), int(parts[2]))

                    elif cmd == "C":
                        mouse.click(Button.left, 1)

                    elif cmd == "P" and len(parts) == 3:
                        btn = Button.left if parts[1] == "L" else Button.right
                        if parts[2] == "1":
                            mouse.press(btn)
                        else:
                            mouse.release(btn)

                except ValueError:
                    # Ignore non-protocol boot messages from the microcontroller
                    continue

        except KeyboardInterrupt:
            # Ensure mouse buttons are never left stuck down on exit
            mouse.release(Button.left)
            mouse.release(Button.right)
            print("\nStopped.")
            sys.exit(0)


if __name__ == "__main__":
    main()
