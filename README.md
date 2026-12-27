# RuView CSI Experiment on an Original ESP32

This repository records a working local RuView setup using an ESP32-D0WD-V3
and a 2.4 GHz Wi-Fi router. The stock RuView firmware targets ESP32-S3 and
ESP32-C6. This experiment built a small custom classic ESP32 firmware that
captures CSI from router ping replies, sends it over USB serial, and forwards
ADR-018 frames to RuView on the same computer.

## Capture pipeline

```mermaid
flowchart LR
    Router["2.4 GHz router"] -->|Ping reply| ESP32["Classic ESP32 CSI firmware"]
    ESP32 -->|USB serial| Bridge["Host bridge"]
    Bridge -->|ADR-018 frames over UDP| RuView["Local RuView server"]
    RuView --> Dashboard["Sensing dashboard"]
```

Check that the receiver lists an active node and its frame count increases before checking the sensing or pose views. [RESULTS.md](docs/RESULTS.md) records the observed rate and expected outputs.

## Result

- RuView accepted live CSI frames from the original ESP32 at approximately 20
  frames per second during a 10-second check.
- RuView listed node 1 as active. The observed node RSSI was about -57 dBm.
- The standard dashboard's sensing view showed signal and presence activity.
- This stream did not produce a visible pose skeleton. The pose endpoint
  returned candidate people whose 17 joint confidences were all zero. RuView's
  renderer hides points with confidence at or below 0.1. No model was available
  to load in the local server. See [LIVE-POSE.md](LIVE-POSE.md).
- The local sensing server and the USB serial bridge were stopped after the
  experiment. The original flash backup remains on the experiment computer.

## Hardware and host observed

- ESP32-D0WD-V3, revision 3.1, 4 MB flash, with CH340 USB serial adapter
- Fedora x86_64 host running rootless Podman
- Host Wi-Fi link to the router on 2.4 GHz channel 2
- The router's saved profile and credentials are read at bridge startup from
  NetworkManager. The password is sent to the board over its local USB cable
  at runtime. It is held in RAM by the firmware and not written to NVS.

Do not copy the hardware-specific SSID, router MAC, USB path, or saved profile
from this experiment into a public deployment. Configure your own values.

## Files

- `classic-csi/src/main.cpp` is the ESP32 firmware. It joins the configured
  access point, pings the gateway every 50 ms, captures CSI for matching
  2.4 GHz frames, and writes validated-shape ADR-018 frames as hex over UART.
- `classic-csi/serial_bridge.py` gets the saved Wi-Fi password from
  NetworkManager and forwards valid UART frames to the local RuView UDP port.
- `classic-csi/platformio.ini` selects the original ESP32 and build settings.
- `docs/COMMANDS.md` is the chronological command and failure record.
- `docs/RESULTS.md` records measurements and limits.
- `docs/RECOVERY.md` explains how to restore the verified 4 MB flash backup.

The backup, raw backup chunks, build output, temporary virtual environment,
and command logs are intentionally excluded from version control. A full flash
image can contain application data and secrets. Keep the local image protected.

## Requirements

- Fedora or another Linux host with Python 3.12+, PlatformIO Core, Podman, and
  NetworkManager. Use the usual distro equivalents on other Linux systems.
- RuView's `ruvnet/wifi-densepose:latest` container image.
- A Wi-Fi profile for a 2.4 GHz network that the ESP32 can join.
- ESP32 connected with a USB data cable and a CH340 driver.
- Python packages `esptool` and `pyserial` for backup and the serial bridge.

## Build and run

1. Clone this repository on the host that has the ESP32 USB connection.
2. Create and configure a Python environment and PlatformIO project variables.
3. Back up the complete flash before first writing firmware.
4. Build and flash the firmware.
5. Start the local RuView server and serial bridge.
6. Verify live frame counts.

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install esptool pyserial
python -m pip install --user platformio
```

Set the SSID and the six router MAC octets for the 2.4 GHz BSSID you intend to
measure. For a BSSID such as `aa:bb:cc:dd:ee:ff`, use six comma-separated hex
bytes. Set the saved NetworkManager profile name separately. Do not put a Wi-Fi
password in shell history or the project files.

```sh
export RUVIEW_WIFI_SSID='your-2.4GHz-SSID'
export RUVIEW_ROUTER_MAC_BYTES='0xaa,0xbb,0xcc,0xdd,0xee,0xff'
export RUVIEW_WIFI_PROFILE='your-saved-NetworkManager-profile'
```

On Fedora, the serial device may need a temporary access-control entry. A
reconnect creates a new device node and may require this again.

```sh
sudo setfacl -m "u:$USER:rw" /dev/ttyUSB0
```

### Save and verify flash

The observed board has 4 MB flash. The tested procedure reads four 1 MB chunks
at a time, then verifies the assembled image against the chip. Run it from the
repository root before flashing.

```sh
set -eu
umask 077
for address in 0x000000 0x100000 0x200000 0x300000; do
  python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 \
    read-flash "$address" 0x100000 "original-$address.bin"
done
cat original-0x000000.bin original-0x100000.bin \
  original-0x200000.bin original-0x300000.bin > original-esp32-flash.bin
sha256sum original-esp32-flash.bin > original-esp32-flash.bin.sha256
python -m esptool --chip esp32 --port /dev/ttyUSB0 \
  verify-flash 0x0 original-esp32-flash.bin
sha256sum -c original-esp32-flash.bin.sha256
```

USB transfer errors can corrupt a long read. Check that every chunk is exactly
1,048,576 bytes and that esptool reports a matching digest. The recorded
backup is 4,194,304 bytes, and its digest is
`fa38586fa5d6bea810edb79db6060af98495b25fefd24cc29bc660528d025230`.

### Build and flash

```sh
pio run -d classic-csi
python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 230400 \
  write-flash 0x10000 classic-csi/.pio/build/classic/firmware.bin
```

This custom image was built for a 4 MB original ESP32 and verified during
upload. Do not use the project's S3 or C6 binary on this chip.

### Start RuView and the USB bridge

The documented run below binds the dashboard, WebSocket, and UDP listener to
loopback. It does not expose the sensing stream to other LAN devices.

```sh
podman run -d --name ruview-classic --network host \
  -e RUVIEW_BIND_ADDR=127.0.0.1 \
  docker.io/ruvnet/wifi-densepose:latest \
  /app/sensing-server --source esp32 \
  --http-port 3002 --ws-port 3003 --udp-port 5005 \
  --ui-path /app/ui --bind-addr 127.0.0.1 \
  --udp-bind 127.0.0.1 --no-mdns

RUVIEW_WIFI_PROFILE='your-saved-NetworkManager-profile' \
  .venv/bin/python classic-csi/serial_bridge.py
```

Open <http://127.0.0.1:3002/ui/index.html>. Check health and node state with:

```sh
curl -fsS http://127.0.0.1:3002/health
curl -fsS http://127.0.0.1:3002/api/v1/nodes
curl -fsS http://127.0.0.1:3002/api/v1/pose/current
```

Stop the bridge with Ctrl-C, then stop and remove the server container:

```sh
podman stop ruview-classic
podman rm ruview-classic
```

See [the command log](docs/COMMANDS.md), [measured results](docs/RESULTS.md),
and [firmware recovery steps](docs/RECOVERY.md) for more detail.
