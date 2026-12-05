# VPK AirPrint — ESP32-S3 All-in-One Wireless Print Server (AI & Developer Handover Spec)

> **Purpose of this file:** Give any developer or AI coding assistant on another machine full context on the **VPK AirPrint** fork of `ngxson/esp32-usb-to-airprint`, including architecture, custom files, REST APIs, build/flash gotchas, and how to add new printer drivers.

---

## 1. Hardware & Default Identity

- **Target MCU:** ESP32-S3 N16R8 (16 MB QIO Flash @ 80 MHz, 8 MB Octal PSRAM @ 80 MHz, native USB OTG Host).
- **USB Wiring:**
  - `UART` USB-C port: Power + Serial flashing/logging (`115200` bps).
  - `USB` (native OTG) USB-C port: Connects to the USB printer via USB OTG cable/adapter.
- **Buttons & Peripherals:**
  - `BOOT` (GPIO 0) / `GPIO 4`: 1 press = scan, 2 presses = print test page, hold 2s = cancel active job, **hold 10s = reset Wi-Fi STA credentials and reboot into SoftAP setup mode**.
  - Optional I2C OLED (SSD1306/SSD1315): `SDA = GPIO 42`, `SCL = GPIO 41` (auto-disabled if absent).
- **Default Runtime Identity (all editable at runtime via Web UI, stored in NVS namespace `vpk_cfg`):**
  - **SoftAP SSID:** `VPK AirPrint` (open by default, IP `192.168.4.1`, auto-enabled if no STA SSID is saved or STA fails 8 retries)
  - **AirPrint / mDNS Printer Name:** `VPK AirPrint`
  - **Local Hostname:** `mayinvpk` → `http://mayinvpk.local`

---

## 2. Running Network Services (All-in-One)

1. **Web UI & Settings API (HTTP Port `80`):**
   - Main UI: `http://mayinvpk.local/` (Svelte 5 + Vite app gzipped into `components/webui/web_assets.c`)
   - Settings, USB Probe & Web OTA: `http://mayinvpk.local/#/settings`
2. **AirPrint / IPP Everywhere & AirScan (TCP Port `631` + mDNS):**
   - Announces `_ipp._tcp` (subtypes `_universal`, `_print`) and `_uscan._tcp` (eSCL) for iPhone, iPad, macOS, Android (Mopria), and Linux.
   - Built-in drivers: 23 Canon PIXMA BJL/IVEC models (see `components/printers/printers.c`).
3. **Universal RAW TCP Print Server (TCP Port `9100` + mDNS `_pdl-datastream._tcp`):**
   - Implemented in `src/raw9100.c`.
   - Transparently streams raw TCP bytes from port `9100` directly to the attached USB printer (`usb_printer_job_begin` → `usb_printer_write` → `usb_printer_flush` → `usb_printer_job_end`).
   - Works with **any USB printer** (HP, Brother, Canon LBP2900/3300, Epson, Xerox, Xprinter/ESC-POS, etc.) from Windows/macOS/Linux using the vendor's native driver configured with a **Standard TCP/IP Port (`mayinvpk.local`, Port `9100`, RAW)**.

---

## 3. Custom & Modified Files (Relative to Upstream `ngxson/esp32-usb-to-airprint`)

### Firmware (C / ESP-IDF 5.5.0)
- `src/settings.h`, `src/settings.c` **(NEW)**: NVS persistence (`vpk_cfg`) for `wifi_ssid`, `wifi_pass`, `ap_ssid`, `ap_pass`, `printer_name`, `hostname`, `driver_override`.
- `src/wifi.h`, `src/wifi.c` **(MODIFIED)**: Loads credentials from `settings_get()`, supports APSTA / SoftAP fallback (`VPK AirPrint` @ `192.168.4.1`), and exposes `wifi_scan_json()` for 2.4 GHz Wi-Fi scanning.
- `src/raw9100.h`, `src/raw9100.c` **(NEW)**: FreeRTOS TCP server on port `9100` forwarding raw print streams directly to the USB Host printer; shares the USB lock with AirPrint so jobs never collide.
- `src/settings_http.h`, `src/settings_http.c` **(NEW)**: HTTP JSON/OTA endpoints plugged into `web_http()` in `src/airprint_esp.c`.
- `src/print_job.h`, `src/print_job.c` **(MODIFIED)**: Adds `print_job_set_override()` so users can manually force any built-in driver from the Web UI.
- `src/airprint_esp.c` **(MODIFIED)**: Uses runtime `settings_get()->printer_name`, wires `settings_http()`, and announces `_pdl-datastream._tcp` (port `9100`).
- `src/main.c` **(MODIFIED)**: Calls `settings_load()`, applies saved `driver_override`, starts `raw9100_start()`, and supports holding `BOOT` 10s to reset Wi-Fi.
- `src/CMakeLists.txt` **(MODIFIED)**: Registers `settings.c`, `settings_http.c`, `raw9100.c` and requires `json` (`cJSON`).

### Web UI (Svelte 5 + TypeScript)
- `web/src/views/SettingsView.svelte` **(NEW)**: Full Vietnamese Settings tab:
  - System status (IP, hostname, OTA partition, free internal RAM & PSRAM)
  - Identity & Wi-Fi config + 2.4 GHz Wi-Fi scanner
  - USB Printer Probe (`VID:PID`, manufacturer, product, serial, IEEE 1284 Device ID) + custom Driver Override dropdown + Test Page button
  - RAW TCP 9100 status & Windows setup instructions
  - Web OTA `.bin` uploader with XHR progress bar
- `web/src/App.svelte`, `web/src/components/Sidebar.svelte` **(MODIFIED)**: Added `#/settings` route ("Cài đặt").
- `tools/pack_web.mjs` **(NEW)**: Node.js equivalent of `tools/gen_web.py` to gzip `web/dist` into `components/webui/web_assets.c` without requiring Python.

---

## 4. Custom HTTP REST API Reference

| Method | Path | Purpose |
|---|---|---|
| `GET` | `/api/settings` | Returns current NVS settings (passwords masked as `*_pass_set`), IP, RSSI, free heap/PSRAM, OTA partition, active driver, and RAW 9100 stats. |
| `POST` | `/api/settings` | Saves JSON settings to NVS, applies `driver_override` live, optionally reboots (`"reboot": true`). |
| `GET` | `/api/wifi/scan` | Scans nearby 2.4 GHz Wi-Fi networks (`[{ssid, rssi, open}]`). |
| `GET` | `/api/usb/probe` | Returns live USB printer descriptors (`vid`, `pid`, `manufacturer`, `product`, `serial`, `device_id`, `bidirectional`, `scanner_present`), auto-matched driver, and full `drivers[]` list. |
| `POST` | `/api/test-page` | Starts a test page print task asynchronously. |
| `POST` | `/api/ota` | Accepts raw ESP32 app `.bin` (`application/octet-stream`), validates magic `0xE9`, flashes next OTA partition (`ota_0`/`ota_1`), sets boot partition, and reboots. |
| `POST` | `/api/reboot` | Schedules a clean `esp_restart()`. |

---

## 5. Build, Package & Flash Rules (Read Carefully!)

### Build Commands
```powershell
# 1. Build Web UI (if web/ was modified)
cd web
npm ci
npm run build
cd ..

# 2. Build ESP32-S3 firmware via PlatformIO (ESP-IDF 5.5.0)
pio run -e esp32s3
```

### Generating Release Binaries
- **OTA binary (for Web UI `/api/ota`):** `.pio/build/esp32s3/firmware.bin`
- **Full USB binary (for flashing at `0x0`):**
  ```powershell
  esptool.py --chip esp32s3 merge_bin -o release/VPK_AirPrint_ESP32S3_Full.bin \
    --flash_mode dio --flash_freq 80m --flash_size 16MB \
    0x0 .pio/build/esp32s3/bootloader.bin \
    0x8000 .pio/build/esp32s3/partitions.bin \
    0xf000 .pio/build/esp32s3/ota_data_initial.bin \
    0x20000 .pio/build/esp32s3/firmware.bin
  ```
- **CRITICAL GOTCHA (ESP32-S3 ROM Bootloader):**
  - **ALWAYS use `--flash_mode dio`** with `merge_bin` and `write_flash` when writing `0x0`.
  - The ESP32-S3 ROM bootloader must read the 2nd-stage bootloader in `DIO` mode; the 2nd-stage ESP-IDF bootloader then switches flash to `QIO @ 80MHz` automatically (`qio_mode: Enabling default flash chip QIO`).
  - Passing `--flash_mode qio` to `merge_bin`/`write_flash` causes an `ets_loader.c 78` / `TG0WDT_SYS_RST` bootloop!

---

## 6. Guide for Future AI: Adding a New Printer Driver at the Office

When the user plugs an unknown office printer into the ESP32-S3 USB OTG port:
1. Ask the user to open `http://mayinvpk.local/#/settings`, click **Dò USB**, and paste the `VID:PID` and `Device ID` (`MFG:...;MDL:...;CMD:...;`).
2. Decide based on `CMD:` / printer family:
   - **Windows printing needed immediately:** Already works out-of-the-box via **RAW TCP Port `9100`** (`mayinvpk.local:9100`) with the vendor's Windows driver!
   - **Canon PIXMA BJL/IVEC variant:** Add a `printer_driver_t` entry in `components/printers/canon_pixma.c` and register it in `components/printers/printers.c`.
   - **PCL / PWG / URF / ESC-POS printer needing AirPrint (iOS/Android):** Implement a new `printer_driver_t` in `components/printers/<name>.c`, add it to `components/printers/CMakeLists.txt` and `components/printers/printers.c`.
   - **Proprietary GDI/CAPT (e.g., Canon LBP2900/3300):** Recommend continuing with **RAW TCP Port `9100`** for Windows, as CAPT requires host-side rendering or a dedicated CAPT rasterizer.
3. Rebuild with `pio run -e esp32s3` and give the user `.pio/build/esp32s3/firmware.bin` to upload via **Web OTA** at `http://mayinvpk.local/#/settings` (no USB cable needed!).
