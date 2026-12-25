# Command and failure log

This is a reproducible command record of the host-side experiment. Commands
that contained hardware-specific SSIDs, BSSIDs, local IPs, or a password are
shown with placeholders. No Wi-Fi password is recorded here.

## Inspect the host and router link

```sh
pwd
ip -br -4 addr
ip -4 route
nmcli -f IN-USE,SSID,CHAN,FREQ,SIGNAL,SECURITY device wifi list --rescan no
iw dev wlp2s0 link
ping -c 2 -W 1 192.168.0.1
```

Observed results were an active 2.4 GHz connection on channel 2, host address
`192.168.0.242/24`, gateway `192.168.0.1`, and initially about -47 dBm RSSI.
The laptop signal later varied around -53 dBm. A 30-ping check had no packet
loss. The router's HTTP page identified a TP-Link-style ISP configuration
page, but did not establish a precise router model.

## Inspect and access the ESP32 USB adapter

```sh
lsusb
lsusb -t
find /dev -maxdepth 3 \
  \( -name 'ttyUSB*' -o -name 'ttyACM*' -o -path '/dev/serial/by-id/*' \) -ls
journalctl -k -b --no-pager -n 40
```

The adapter was a CH340, USB ID `1a86:7523`. Early cable/port connections
produced USB `-71` errors. The later stable device was `/dev/ttyUSB0`.
Temporary Fedora access used:

```sh
pkexec /usr/bin/setfacl -m u:YOUR_LINUX_USER:rw /dev/ttyUSB0
```

or, in an ordinary interactive terminal:

```sh
sudo setfacl -m "u:$USER:rw" /dev/ttyUSB0
```

The ACL applies to that device node. Reconnecting can replace the node. A
privileged `usbreset 001/008` attempt stalled while waiting for polkit and later
reported `No such device`; unplug/reconnect restored the adapter.

## Identify the chip and flash

```sh
python3 -m venv .venv
. .venv/bin/activate
python -m pip install esptool pyserial
python -m esptool --port /dev/ttyUSB0 flash-id
```

Observed silicon was ESP32-D0WD-V3 revision 3.1 and the detected flash size was
4 MB. The first complete 4 MB `read-flash` operation failed at about 90 percent
with `Corrupt data, expected 0x1000 bytes but received 0xf17 bytes`. Reads of
four 1 MB sections succeeded. The assembled file later passed both esptool
digest verification and `sha256sum -c`.

```sh
umask 077
python -m esptool --port /dev/ttyUSB0 --baud 460800 \
  read-flash 0x000000 0x100000 original-0x000000.bin
python -m esptool --port /dev/ttyUSB0 --baud 460800 \
  read-flash 0x100000 0x100000 original-0x100000.bin
python -m esptool --port /dev/ttyUSB0 --baud 460800 \
  read-flash 0x200000 0x100000 original-0x200000.bin
python -m esptool --port /dev/ttyUSB0 --baud 460800 \
  read-flash 0x300000 0x100000 original-0x300000.bin
cat original-0x000000.bin original-0x100000.bin \
  original-0x200000.bin original-0x300000.bin > original-esp32-flash.bin
python -m esptool --port /dev/ttyUSB0 \
  verify-flash 0x0 original-esp32-flash.bin
sha256sum original-esp32-flash.bin > original-esp32-flash.bin.sha256
sha256sum -c original-esp32-flash.bin.sha256
```

This backup is private local state and is excluded from Git. Details for
writing it back are in [RECOVERY.md](RECOVERY.md).

## Install the build tool

PlatformIO was already installed on the observed host at
`/home/sifat/.platformio/penv/bin/pio`. Its version reported 8.0.0 for the
Espressif platform. The classic firmware was built for `esp32dev` with Arduino
ESP32 3.3.12.

```sh
python -m pip install --user platformio
pio run -d classic-csi
```

The initial build succeeded with 922,388 bytes of firmware. A subsequent build
after adding the UART Wi-Fi profile handshake succeeded at 925,504 bytes. The
final small UART polling adjustment built successfully at 925,504 bytes.
Build sizes vary a little with toolchain versions.

## Firmware attempt one: passive CSI

The first source version put the radio on channel 2 in promiscuous mode,
registered the CSI callback, and formatted ADR-018 frames on the UART. It
built, flashed, and booted. A bridge process started with:

```sh
RUVIEW_WIFI_PROFILE='SAVED_PROFILE_NAME' \
  .venv/bin/python classic-csi/serial_bridge.py \
  --serial-port /dev/ttyUSB0 --udp-port 5005
```

The passive version did not create traffic for this ESP32 to measure. During
the observed run the bridge reported zero CSI frames. This led to the router
ping method in the final source.

## Firmware attempt two: ping the router

The custom firmware connects as a station using the configured SSID and BSSID,
then pings the local gateway. The bridge passes the saved NetworkManager
password over USB serial after the firmware requests it. This was tested with
the user's saved profile. The current repository uses build environment
variables for network identifiers so a public clone can configure its own.

Set these before building:

```sh
export RUVIEW_WIFI_SSID='your-2.4GHz-SSID'
export RUVIEW_ROUTER_MAC_BYTES='0xaa,0xbb,0xcc,0xdd,0xee,0xff'
export RUVIEW_WIFI_PROFILE='your-saved-NetworkManager-profile'
pio run -d classic-csi
```

Flash the generated application at `0x10000`:

```sh
python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 230400 \
  write-flash 0x10000 classic-csi/.pio/build/classic/firmware.bin
```

The first retry to upload the router-ping build failed with a busy/disappeared
serial port and EIO. Fedora logged CH340 modem-status errors and USB protocol
`-71`. A polkit-authorized `usbreset 001/008` attempt ended with `No such
device`. After physically reconnecting the board, temporary access was restored
and the application upload completed with `Hash of data verified`.

## RuView container setup

The host first pulled the upstream image:

```sh
podman pull docker.io/ruvnet/wifi-densepose:latest
```

An initial simulated container launch failed with status 64 because the
`openssl` executable was not installed on the host, leaving the required API
token empty. A generated token was then used, and the simulation server passed
its health check on port 3000. It was only used as an early server smoke check.

For the final local hardware test, the sensing server ran on loopback, with
HTTP 3002, WebSocket 3003, and UDP 5005:

```sh
RUVIEW_BIND_ADDR=127.0.0.1 podman run -d --name ruview-classic \
  --network host -e RUVIEW_BIND_ADDR \
  docker.io/ruvnet/wifi-densepose:latest \
  /app/sensing-server --source esp32 \
  --http-port 3002 --ws-port 3003 --udp-port 5005 \
  --ui-path /app/ui --bind-addr 127.0.0.1 \
  --udp-bind 127.0.0.1 --no-mdns

curl -fsS http://127.0.0.1:3002/health
curl -fsS http://127.0.0.1:3002/api/v1/nodes
```

The dashboard loaded with HTTP 200. A separate ingest check used a temporary
container and UDP port 5015. It sent 48 generated test frames, then observed
one node and 48 datagrams. That test verified RuView transport and decoding,
not physical CSI or pose accuracy.

## Run the bridge and verify live data

The bridge obtains the password for the named NetworkManager profile using
`nmcli --show-secrets`. It does not print the password. Start the server first.

```sh
RUVIEW_WIFI_PROFILE='your-saved-NetworkManager-profile' \
  .venv/bin/python classic-csi/serial_bridge.py \
  --serial-port /dev/ttyUSB0 --udp-port 5005
```

The verified startup messages were `READY Wi-Fi connected`, `READY classic
ESP32 CSI`, and `First CSI frame: 2417 MHz, -56 dBm, 64 samples`. The live node
RSSI was roughly -57 dBm. A 10-second health check observed 200 new datagrams,
about 20 FPS. The device was later observed at roughly 20.03 frames per second.

```sh
curl -fsS http://127.0.0.1:3002/health
curl -fsS http://127.0.0.1:3002/api/v1/nodes
curl -fsS http://127.0.0.1:3002/api/v1/sensing/latest
curl -fsS http://127.0.0.1:3002/api/v1/pose/current
```

While testing, a temporary user systemd unit kept the bridge running and
restarted it if it exited:

```sh
systemd-run --user --unit=ruview-classic-bridge \
  --property=Restart=on-failure --property=RestartSec=3s \
  /home/sifat/Projects/ruview-local/.venv/bin/python \
  /home/sifat/Projects/ruview-local/classic-csi/serial_bridge.py

journalctl --user -u ruview-classic-bridge -n 20 --no-pager
systemctl --user stop ruview-classic-bridge
```

The final user instruction was to stop the experiment. The unit was stopped
and RuView containers exited. For a fresh documented manual run, use the
foreground bridge command above.

## Pose endpoint inspection

```sh
python - <<'PY'
import json
import urllib.request

for path in ("/api/v1/nodes", "/api/v1/sensing/latest", "/api/v1/pose/current"):
    with urllib.request.urlopen("http://127.0.0.1:3002" + path) as response:
        data = json.load(response)
    if path.endswith("current"):
        print("source", data["source"], "total", data["total_persons"])
        for person in data["persons"]:
            print(person["id"], len(person["keypoints"]),
                  sorted({point["confidence"] for point in person["keypoints"]}))
    else:
        print(path, data)
PY
```

The actual response had 17 named keypoints per generated candidate and every
confidence was `0.0`. The bundled pose renderer filters confidence values at
or below `0.1`. No models were listed by the local server. The empty skeleton
view and overlapping pose labels therefore matched the API data. A visual
pose-fusion demo that uses webcam ground truth is a separate workflow.
