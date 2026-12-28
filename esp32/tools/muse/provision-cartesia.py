"""Store or remove a Cartesia key using the Cardputer's wired USB console."""
import argparse
import getpass
import re
import time

import serial


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("--clear", action="store_true", help="return to local speech")
    args = parser.parse_args()

    key = "" if args.clear else getpass.getpass("Cartesia API key: ").strip()
    if not args.clear and not re.fullmatch(r"sk_car_[A-Za-z0-9_-]{9,152}", key):
        parser.exit(2, "Expected a Cartesia key beginning with sk_car_.\n")
    try:
        with serial.Serial(args.port, 115200, timeout=0.25, write_timeout=2, exclusive=True) as device:
            device.reset_input_buffer()
            device.write(f"\n>cartesia_key={key}\n".encode("ascii"))
            deadline = time.monotonic() + 8
            response = b""
            while time.monotonic() < deadline:
                response = (response + device.read(256))[-512:]
                if b"@cartesia_key ok" in response:
                    print("Local voice selected." if args.clear else "Cartesia key saved.")
                    return
                if b"@cartesia_key error" in response:
                    parser.exit(1, "The Cardputer rejected the key.\n")
    except serial.SerialException as error:
        parser.exit(1, f"USB serial error: {error}\n")
    parser.exit(1, "No acknowledgement. Check the port and firmware version.\n")


if __name__ == "__main__":
    main()
