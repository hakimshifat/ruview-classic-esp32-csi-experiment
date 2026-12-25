"""Forward ADR-018 frames from the ESP32 UART to a local RuView receiver."""

import argparse
import os
import socket
import struct
import subprocess
import time

import serial

HEADER = struct.Struct("<IBBHIIbbBB")
MAGIC = 0xC5110001
FRAME_SIZE = HEADER.size + 128
PREFIX = b"CSI "


def send_wifi_profile(uart, profile):
    result = subprocess.run(
        ["nmcli", "--show-secrets", "--escape", "no", "-g", "802-11-wireless-security.psk",
         "connection", "show", "id", profile],
        check=True, stdout=subprocess.PIPE,
    )
    password = result.stdout.rstrip(b"\r\n")
    if not 8 <= len(password) <= 64:
        raise RuntimeError(f"No usable Wi-Fi password in profile {profile!r}")
    uart.write(b"W" + bytes([len(password)]) + password)
    uart.flush()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial-port", default="/dev/ttyUSB0")
    parser.add_argument("--udp-port", type=int, default=5005)
    parser.add_argument("--wifi-profile", default=os.getenv("RUVIEW_WIFI_PROFILE", ""))
    args = parser.parse_args()
    if not args.wifi_profile:
        parser.error("set RUVIEW_WIFI_PROFILE to a saved NetworkManager profile name")
    sent = 0
    next_report = time.monotonic() + 10
    with serial.Serial(port=None, baudrate=115200, timeout=1, exclusive=True) as uart:
        uart.dtr = False
        uart.rts = False
        uart.port = args.serial_port
        uart.open()
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp:
            udp.connect(("127.0.0.1", args.udp_port))
            print(f"Listening on {args.serial_port}, forwarding to UDP {args.udp_port}", flush=True)
            while True:
                line = uart.read_until(size=512)
                if line.startswith(PREFIX):
                    encoded = line[len(PREFIX):].strip()
                    if len(encoded) == FRAME_SIZE * 2:
                        try:
                            frame = bytes.fromhex(encoded.decode("ascii"))
                        except ValueError:
                            continue
                        magic, node, antennas, subcarriers, mhz, _, rssi, *_ = HEADER.unpack_from(frame)
                        if (magic, node, antennas, subcarriers, mhz) == (MAGIC, 1, 1, 64, 2417):
                            udp.send(frame)
                            sent += 1
                            if sent == 1:
                                print(f"First CSI frame: {mhz} MHz, {rssi} dBm, {subcarriers} samples", flush=True)
                elif line.strip() == b"RUVIEW-CLASSIC WIFI PROFILE NEEDED":
                    send_wifi_profile(uart, args.wifi_profile)
                elif line.startswith((b"READY ", b"ERROR ")):
                    print(line.decode("ascii", errors="replace").strip(), flush=True)

                if time.monotonic() >= next_report:
                    print(f"Forwarded {sent} CSI frames", flush=True)
                    next_report = time.monotonic() + 10


if __name__ == "__main__":
    main()
