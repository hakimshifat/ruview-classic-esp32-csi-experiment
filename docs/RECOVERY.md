# Restore the original ESP32 flash

The experiment saved the full 4 MB image as `original-esp32-flash.bin` on the
original host. The file is excluded from Git because flash contents can include
private data. Confirm that you have the image before attempting recovery.

1. Connect the same board and identify its port. Do not assume it remains
   `/dev/ttyUSB0` after reconnecting.
2. Confirm the chip and flash capacity.
3. Check the saved image digest and its 4,194,304-byte size.
4. Write it back at address zero and verify it against flash.

```sh
python -m esptool --chip esp32 --port /dev/ttyUSB0 chip-id
python -m esptool --chip esp32 --port /dev/ttyUSB0 flash-id
stat -c '%s %n' original-esp32-flash.bin
sha256sum -c original-esp32-flash.bin.sha256
python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 230400 \
  write-flash 0x0 original-esp32-flash.bin
python -m esptool --chip esp32 --port /dev/ttyUSB0 \
  verify-flash 0x0 original-esp32-flash.bin
```

Writing the image restores the saved contents across the full 4 MB flash,
including the former application and saved board settings. Keep the image
private. If it is missing or its checksum fails, do not substitute another
board's image.
