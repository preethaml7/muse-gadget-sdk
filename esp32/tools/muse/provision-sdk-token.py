"""Install a Muse Gadget SDK token over the Cardputer's USB console."""
import argparse
import getpass
import re
import time

import serial


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", help="USB serial device, e.g. /dev/cu.usbmodem14401")
    args = parser.parse_args()

    token = getpass.getpass("Muse Gadget SDK token: ").strip()
    if not re.fullmatch(r"mgst_[A-Za-z0-9_-]{42}[AEIMQUYcgkosw048]", token):
        parser.exit(2, "Expected a valid Muse Gadget SDK token from gadgets.muse.ai.\n")

    try:
        with serial.Serial(args.port, 115200, timeout=0.25, write_timeout=2) as device:
            device.reset_input_buffer()
            device.write(f"\n>sdk_token={token}\n".encode("ascii"))
            response = bytearray()
            deadline = time.monotonic() + 8
            while time.monotonic() < deadline:
                response.extend(device.read(256))
                if b"@sdk_token ok" in response:
                    print("Token saved. Pair the Cardputer in the Muse app after it restarts.")
                    return
                if b"@sdk_token error" in response:
                    parser.exit(1, "The firmware rejected the token.\n")
                del response[:-512]
    except serial.SerialException as error:
        parser.exit(1, f"USB serial error: {error}\n")
    parser.exit(1, "The firmware did not acknowledge the token. Check the port and close any serial monitor.\n")


if __name__ == "__main__":
    main()
