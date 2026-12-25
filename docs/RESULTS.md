# Experiment results

## Environment

The host was Fedora x86_64 with rootless Podman, Python 3.14, and a
NetworkManager Wi-Fi connection on 2.4 GHz channel 2. The board identified as
ESP32-D0WD-V3 revision 3.1 with 4 MB flash, connected through a CH340 serial
adapter. RuView ran from `docker.io/ruvnet/wifi-densepose:latest`.

The router was reachable at `192.168.0.1`. The computer's address was
`192.168.0.242`. Those were observations from the experiment, not fixed values
for another network.

## Successful checks

- The original 4 MB flash was read in four 1 MB sections. `esptool verify-flash`
  reported a digest match for the assembled image.
- The custom PlatformIO firmware built successfully for `esp32dev` and used
  925,504 bytes of the configured 1,310,720-byte application partition in one
  build. The later UART handshake change built to a 935,456-byte image.
- The firmware upload reported that the written data hash was verified.
- A bridge-only PTY test checked the password handshake using a dummy password
  and forwarded an example 148-byte ADR-018 frame to a loopback UDP socket.
- A separate RuView UDP ingest check sent 48 generated ADR-018 test frames and
  observed one registered node and 48 received datagrams.
- With the real ESP32 connected, the bridge printed `READY Wi-Fi connected`,
  `READY classic ESP32 CSI`, and the first live CSI frame at 2417 MHz with
  roughly -56 dBm RSSI.
- A 10-second check measured 200 new live datagrams, approximately 20.0 frames
  per second. RuView listed node 1 as active. A later health check showed 3,922
  frames, with a 20.03 Hz node rate.
- The bridge and containers were stopped on request. They are not expected to
  be running after reboot or clone.

## Approaches that failed

- The stock RuView CSI firmware does not target the original ESP32. Its regular
  supported targets are ESP32-S3 and ESP32-C6, so the repository built an
  independent Arduino/ESP-IDF based test instead.
- The first custom image listened passively on channel 2. It booted, but the
  bridge forwarded zero frames during the observed interval.
- A complete 4 MB flash read in one operation failed near 90 percent with
  `Corrupt data`. Four smaller reads succeeded and the assembled image passed
  esptool verification.
- A first re-upload attempt failed because the CH340 adapter returned I/O
  errors and the port became unavailable. A cable/port reconnect restored the
  serial device. The subsequent application upload completed and hash
  verification passed.
- Fedora logged USB protocol `-71` enumeration errors on earlier cable/port
  attempts. The stable connection later enumerated as `/dev/ttyUSB0`.

## Pose display

The live `/api/v1/pose/current` endpoint returned candidates with 17 keypoints,
but every joint confidence was zero. The UI renderer drops joints at or below
0.1, so it cannot draw a skeleton from that response. The live sensing feed did
report presence and motion. These are different outputs from a meaningful,
validated pose estimate. See [LIVE-POSE.md](../LIVE-POSE.md).

## Limits

This confirms capture and transport of CSI-shaped frames from the classic ESP32
to RuView. It does not validate accuracy for room geometry, person count,
breathing, heart rate, falls, or body pose. The payload samples 128 bytes from
the CSI callback and describes them as 64 complex subcarriers. This custom
prototype is not the official RuView board firmware, and sensor placement or
router traffic can change the observed frame rate and signal behavior.
