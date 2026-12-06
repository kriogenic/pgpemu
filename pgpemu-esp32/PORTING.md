# pgpemu-esp32 on ESP32-S3

On the `s3dev` branch this folder is a port of the original `pgpemu-esp32`
(ESP-IDF 4.4.4, ESP32) to ESP-IDF 5.4.4 on the Waveshare ESP32-S3-Touch-AMOLED-1.75.
The original ESP32 version is still on `master`.

## Build and flash (Windows, with ../idf.ps1)

    cd pgpemu-esp32
    powershell -NoProfile -ExecutionPolicy Bypass -File ..\idf.ps1 set-target esp32s3
    powershell -NoProfile -ExecutionPolicy Bypass -File ..\idf.ps1 build
    powershell -NoProfile -ExecutionPolicy Bypass -File ..\idf.ps1 -p COMx flash monitor

`set-target` only needs running once; it generates `sdkconfig` from `sdkconfig.defaults`.
## Secrets on the micro SD card

At boot the firmware mounts the micro SD card (FAT32) and reads `secrets.csv` from
its root folder, one device per line:

    name,mac,key,blob
    BluePGP,7C:BB:8A:xx:xx:xx,<32 hex digits>,<512 hex digits>

- `mac` is 6 bytes, `key` 16 bytes, `blob` 256 bytes, written as hex. Colons, dashes,
  spaces and `0x` prefixes inside a hex column are ignored.
- Lines starting with `#` and the `name,...` header line are skipped.
- The device chosen in the serial `X` menu picks the row: device 0 is the first
  device line, device 1 the second, and so on.
- `../secrets/secrets_to_csv.py secrets.yaml secrets.csv` converts an existing
  `secrets.yaml`; `../secrets/secrets.example.csv` shows the layout.
- If there is no card, no file, or no valid line for the chosen device, the firmware
  falls back to secrets stored in NVS by `../secrets/secrets_upload.py`.
- SD slot pins (SDMMC 1-bit): CLK GPIO2, CMD GPIO1, D0 GPIO3. The card is unmounted
  again after reading, so it can be swapped while the device is off.

## What changed

- Build: `idf_component_register` in `main/CMakeLists.txt`; Makefiles, `component.mk`,
  the old `sdkconfig` and `dependencies.lock` removed. New `sdkconfig.defaults` targets
  esp32s3, 16MB flash, Bluedroid BLE-only GATT server with the 4.2 advertising API,
  4 connections, software Wi-Fi/BT coexistence, vTaskList for the `T` command.
- Partitions: 16MB layout, 6MB factory app (room for a display UI later) and a spare
  `storage` partition.
- Console: the board's USB-C is the S3's native USB-Serial-JTAG, so the serial menu now
  reads/writes through the `usb_serial_jtag` driver (falls back to UART if the console
  is switched to UART in menuconfig). The menu reads one key at a time instead of
  using UART events.
- BLE: `esp_mac.h`; the clone MAC is derived by subtracting 2 across the whole 48-bit
  address (the old code broke if the last byte was 0 or 1); `esp_base_mac_addr_set`
  errors are now checked.
- `esp32/rom/crc.h` -> `esp_rom_crc.h`; `esp_random.h` includes; `%d` formats for
  `uint32_t`/`TickType_t` fixed for the IDF 5 toolchain.
- Wi-Fi (powerbank ping): `esp_netif_init` + default event loop + default STA netif
  before `esp_wifi_init`, as IDF 5 requires.
- LED and button: `led_output.*` and `button_input.*` removed, with their settings
  (`use_led`, `use_button`, `led_interactions`) and menu keys `i`, `B`, `O`.
  `pgp_led_handler.c` still decodes the app's LED patterns and drives auto-catch/spin.
- Task stacks raised for IDF 5's larger logging/NVS stack use: stats 2048->4096
  (overflowed on boot once secrets were present), autobutton 3072->4096, serial menu 4096->6144.
- Small fix: `read_stored_settings(false)` no longer gives back a mutex it didn't take.

## Tested on the board

Builds clean (0 warnings) with ESP-IDF v5.4.4. Confirmed on the board: boot, serial
menu, `secrets_upload.py` over USB-Serial-JTAG, and loading `secrets.csv` from the SD card.
