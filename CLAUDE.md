# CLAUDE.md

Guide for AI agents working on this repo. Keep it short and up to date: when you change
something listed here (pins, tasks, menu keys, workflow), update this file in the same commit.

## What this is

A Pokemon Go Plus (PGP) emulator: the board pretends to be a PGP over BLE, completes the
app's certificate handshake with secrets dumped from a real PGP, decodes the LED patterns
the app sends, and "presses the button" to auto-catch Pokemon and auto-spin Pokestops.

- Fork of spezifisch's `pgpemu-esp32`, originally ESP-IDF 4.4.4 on an ESP32-WROOM-32.
- Branch `s3dev`: ported to **ESP-IDF v5.4.4** on the **Waveshare ESP32-S3-Touch-AMOLED-1.75**.
  This is the active branch. `master` still holds the original ESP32 code; don't merge into it.
- `pgpemu-esp32/PORTING.md` lists every change made for the port. Read it before touching
  BLE, the console or the build config.

## Layout

    pgpemu-esp32/            ESP-IDF project (the firmware)
      CMakeLists.txt         project(pgpemu)
      sdkconfig.defaults     the real config source (sdkconfig itself is git-ignored)
      partitions.csv         16MB layout: nvs, phy_init, 6MB factory app, spare storage
      main/                  all firmware sources (one component)
      main/pc/               host-side test helpers (aes, cert-test), not built for the board
    secrets/                 Python tools: secrets_upload.py (serial -> NVS),
                             secrets_to_csv.py (yaml -> SD csv), example files
    README.md                user-facing docs

## Board facts

- ESP32-S3, 16MB flash, 8MB PSRAM. USB-C is the S3's native USB-Serial-JTAG (console + flashing).
- Display CO5300 466x466 QSPI AMOLED, touch CST9217 (I2C), PMU AXP2101. **None of these are
  driven yet**; a display/touch UI is a possible future job (the 6MB app partition leaves room).
- Buttons: BOOT and PWR only. No RGB LED. The original LED/button code was removed on purpose
  (user decision: they may build their own UI later). Don't re-add `led_output`/`button_input`.
- Micro SD: SDMMC 1-bit, CLK GPIO2, CMD GPIO1, D0 GPIO3.

## Firmware map (main/)

Boot order is in `pgpemu.c` `app_main`: serial menu -> log levels -> NVS -> settings ->
powerbank -> secrets (SD first, then NVS) -> stats -> autobutton task -> bluetooth.
If no valid secrets are found it logs an error and stops before starting BLE.

| Area | Files |
|---|---|
| BLE stack setup, clone MAC (base MAC = PGP MAC - 2 across 48 bits) | `pgp_bluetooth.c` |
| Advertising (Bluedroid 4.2 API) | `pgp_gap.c` |
| GATT services: battery, LED/button, certificate | `pgp_gatts.c/.h` |
| Certificate handshake state machine, per-connection state (max 4) | `pgp_handshake.c`, `pgp_handshake_multi.c`, `pgp_cert.c` |
| LED pattern decoding, decides when to press | `pgp_led_handler.c` |
| Delayed/randomised button press task | `pgp_autobutton.c` |
| Secrets: SD card `secrets.csv` | `sd_secrets.c` |
| Secrets: NVS slots (fallback, filled by `secrets_upload.py`) | `config_secrets.c`, `secrets.c` (globals `PGP_MAC`, `PGP_DEVICE_KEY`, `PGP_BLOB`, `PGP_CLONE_NAME`) |
| Settings struct + mutex, saved in NVS | `settings.c`, `config_storage.c`, `nvs_helper.c` |
| Serial menu (keys `?`/`h` help, `X` device menu, `s`/`S` settings, `l` verbose, `T` tasks, ...) | `uart.c` |
| Powerbank keep-alive Wi-Fi ping | `powerbank.c`, `wifi.c` |
| Runtime stats | `stats.c` |
| Log tags and level presets | `log_tags.c/.h` |

Rules that matter in this code:
- Every read/write of `settings` must hold `settings.mutex` (use the helpers in `settings.c`).
  `app_main` holds it during boot and releases it with `settings_ready()`.
- Task stacks were raised for IDF 5 (stats 4096, autobutton 4096, powerbank 4096, serial menu 6144,
  main task 6144). A stack overflow on boot was seen at 2048, so don't shrink them.
- The serial menu uses the `usb_serial_jtag` driver, reading one key at a time.
- Keep the build at 0 warnings; IDF 5 is strict about `%d` vs `uint32_t`/`TickType_t` (use `PRIu32` etc).
- New source files must be added to `SRCS` in `main/CMakeLists.txt`, and new IDF components to `REQUIRES`.

## Secrets

Never commit real secrets (`secrets.yaml`, `secrets.csv`, dumps). Only the `*.example.*` files
belong in git. `secrets.csv` format: `name,mac,key,blob` in hex (6, 16, 256 bytes); row N
(counting from 0, skipping `#` lines and the header) is device N in the `X` menu.

## Build and flash

The user builds and flashes on Windows, from their local clone
`C:\Users\Kriogenic\source\repos\pgps3dev`, with a git-ignored helper `idf.ps1` in the repo
root that points at `C:\Espressif\frameworks\esp-idf-v5.4.4`:

    cd pgpemu-esp32
    powershell -NoProfile -ExecutionPolicy Bypass -File ..\idf.ps1 set-target esp32s3   # once
    powershell -NoProfile -ExecutionPolicy Bypass -File ..\idf.ps1 build
    powershell -NoProfile -ExecutionPolicy Bypass -File ..\idf.ps1 -p COMx flash monitor

Anywhere else: `idf.py set-target esp32s3 && idf.py build`.

Building in a cloud container (to check a change compiles): `dl.espressif.com` may be blocked.
Clone esp-idf `v5.4.4` from GitHub with submodules, run `idf_tools.py install --targets esp32s3`,
then `IDF_PIP_WHEELS_URL= python tools/idf_tools.py install-python-env --no-constraints`, and
`export IDF_PYTHON_CHECK_CONSTRAINTS=no` before `. ./export.sh`.

There is no automated test suite; the real test is the board. Ask the user to flash and report.

## Workflow rules (from the user)

1. Make the change and check it builds clean.
2. Put changed files in the user's local folder so they can flash it.
3. **Only after the user confirms it works on the board**, commit and push it to `s3dev` as a backup.
   Commit author: `Krion <389938+kriogenic@users.noreply.github.com>`.
4. Update `PORTING.md` (and this file, if relevant) with what changed.

If you push from a different clone than the user's PC, their local git falls behind; they sync
with `git fetch` then `git reset origin/s3dev` (mixed reset keeps their working files).
