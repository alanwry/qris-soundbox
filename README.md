# QRIS Sound Box (ESP32 + QrisPay MQTT TLS)

Firmware ESP32 untuk perangkat **QRIS Sound Box** berbasis layar TFT 240×320, audio I2S (`MAX98357A`), dan integrasi **MQTT over TLS** ke server **QrisPay**. Perangkat mendukung tampilan **QRIS Dinamis** (di-generate langsung di ESP32 dari `qr_string`), pemutaran suara nominal transaksi dalam Bahasa Indonesia melalui LittleFS, serta web portal lokal untuk mengunggah gambar QR/logo statis dan file audio `.mp3`.

> **Catatan Keamanan & Setup Kredensial:**
> Kredensial MQTT (`MQTT_SERVER`, `MQTT_USER`, `MQTT_PASS`, `MQTT_CLIENT`) dipisahkan ke file `src/secrets.h` (diabaikan oleh `.gitignore`). Sebelum compile, salin [src/secrets.example.h](src/secrets.example.h) menjadi `src/secrets.h` dan isi kredensial Anda.

---

## Fitur Utama

- **QRIS Dinamis via MQTT TLS:** Menerima payload JSON (`qr_string`, `amount`/`total_pay`, `order_id`, `expires_at`), merender QR Code tajam langsung di LCD menggunakan encoder internal (`qrcode_gen`), lengkap dengan nominal `Rp` dan hitung mundur masa berlaku.
- **Auto-Idle & Fallback Gambar Statis:** Saat QR dibayar (`paid`), kedaluwarsa (`expired` atau melewati `expires_at`), atau tidak ada transaksi, layar kembali menampilkan gambar `/qris.jpg` di LittleFS (bisa diisi logo toko atau QRIS statis).
- **Text-to-Speech Nominal (MP3):** Menyebutkan nominal pembayaran secara otomatis hingga satuan triliun menggunakan kombinasi potongan audio `.mp3` di LittleFS.
- **Arsitektur Multi-Task FreeRTOS (Anti-Blocking):** Pemutaran audio, pembacaan tombol/LED/buzzer, UI LCD + Web Server, dan koneksi MQTT TLS dipisah ke task masing-masing agar layar dan tombol tetap responsif saat proses handshake TLS/reconnect.
- **Deteksi Mode Hardware Otomatis:** Mendeteksi pin `LCD_TYPE` (GPIO 18) saat boot untuk memilih mode **Non-Touchscreen** (tombol fisik) atau **Touchscreen** (`tft.getTouch()`).
- **Menu Pengaturan di LCD:** Scan & hubungkan WiFi (dengan keyboard karakter di layar), atur volume speaker, atur kecerahan layar (PWM), aktifkan web server upload, cek status perangkat, dan system reset.

---

## Struktur Proyek

| Folder / File | Fungsi |
|---|---|
| [hardware/](hardware/) | Desain skematik, PCB, dan proyek KiCad (`*.kicad_sch`, `*.kicad_pcb`, `*.kicad_pro`) |
| [src/src.ino](src/src.ino) | Sketch utama Arduino IDE (`setup()`), inisialisasi LittleFS/LCD/Audio/WiFi/MQTT, dan 4 task FreeRTOS |
| [src/config.h](src/config.h) | Konfigurasi versi firmware (`V1.5.0`), topik MQTT, mapping pin GPIO, dan daftar file audio wajib |
| [src/secrets.example.h](src/secrets.example.h) | Template kredensial broker MQTT (salin menjadi `src/secrets.h` yang tidak di-track Git) |
| [src/mqtt_client.h](src/mqtt_client.h) / [src/mqtt_client.cpp](src/mqtt_client.cpp) | Koneksi MQTT TLS (ISRG Root X1 + X2), sinkronisasi NTP, subscribe topik dinamis, dan handler `qr`/`paid`/`expired` |
| [src/lcd_control.h](src/lcd_control.h) / [src/lcd_control.cpp](src/lcd_control.cpp) | Rendering QRIS dinamis/statis (`TJpg_Decoder`) dan mesin state seluruh menu UI TFT 240×320 |
| [src/qrcode_gen.h](src/qrcode_gen.h) / [src/qrcode_gen.cpp](src/qrcode_gen.cpp) | Encoder QR Code mandiri (ISO/IEC 18004, Byte mode, ECC Level L, Versi 1–20 hingga 858 byte) |
| [src/audio_control.h](src/audio_control.h) / [src/audio_control.cpp](src/audio_control.cpp) | Engine I2S `MAX98357A`, antrean playlist thread-safe, dan algoritma terbilang nominal |
| [src/button_control.h](src/button_control.h) / [src/button_control.cpp](src/button_control.cpp) | Pembacaan tombol fisik (`BACK`, `DOWN`, `UP`, `OK`) atau zona sentuh virtual, lengkap dengan fast-scroll & long-press |
| [src/buzzer_control.h](src/buzzer_control.h) / [src/buzzer_control.cpp](src/buzzer_control.cpp) | Nada buzzer non-blocking (boot, upload, keybeep) dan blocking reset |
| [src/led_control.h](src/led_control.h) / [src/led_control.cpp](src/led_control.cpp) | Indikator LED status sistem (`LED_RUN`), WiFi (`LED_NET`), dan aktivitas audio (`LED_DAT`) |
| [src/web_server.h](src/web_server.h) / [src/web_server.cpp](src/web_server.cpp) | Web server HTTP on-demand (port `80`) untuk upload gambar QR/logo (auto-crop & resize 240×320) dan manajemen `.mp3` |

---

## Arsitektur Task FreeRTOS

| Task | Core | Prioritas | Stack | Tugas |
|---|---|---|---|---|
| `TaskAudioCode` | Core 0 | 3 | 8192 | Menjalankan `audio_loop()` untuk decoding MP3 ke I2S tanpa putus |
| `TaskHardwareCode` | Core 0 | 2 | 2048 | Menjalankan `update_leds()`, `update_buzzer()`, dan `update_buttons()` (jika mode Non-Touchscreen) |
| `TaskNetworkCode` | Core 1 | 2 | 8192 | Menjalankan `web_server_loop()`, `check_wifi_reconnect()`, dan `update_ui()` |
| `TaskMqttCode` | Core 1 | 1 | 12288 | Menjalankan `mqtt_loop()` secara terpisah agar TLS handshake/reconnect tidak memblokir LCD & tombol |

---

## Mapping Pin Hardware ([src/config.h](src/config.h))

| Komponen | Pin / Konstanta | GPIO | Keterangan |
|---|---|---|---|
| Buzzer | `BUZ_PIN` | `2` | Output nada (`tone`) |
| LED Run | `LED_RUN_PIN` | `40` | Berkedip tiap 500 ms tanda loop hidup |
| LED Network | `LED_NET_PIN` | `41` | Menyala saat WiFi terhubung |
| LED Audio/Data | `LED_DAT_PIN` | `42` | Menyala saat audio diputar |
| TFT SPI | `TFT_MISO` / `TFT_MOSI` / `TFT_SCK` | `12` / `13` / `11` | Bus SPI layar TFT |
| TFT Control | `TFT_DC` / `TFT_RST` / `TFT_CS` | `14` / `21` / `47` | Kontrol layar ILI9341 |
| TFT Backlight | `TFT_LED` | `10` | Kontrol kecerahan PWM |
| Tombol Fisik | `BTN_BACK` / `BTN_DOWN` / `BTN_UP` / `BTN_OK` | `7` / `15` / `16` / `17` | Input `INPUT_PULLUP` (aktif `LOW`) |
| Audio I2S (`MAX98357A`) | `I2S_DIN` / `I2S_BCLK` / `I2S_LRCLK` | `4` / `5` / `6` | Output audio I2S |
| Touch SPI | `T_CS` / `T_IRQ` | `9` / `3` | Mapping pin layar sentuh |
| Deteksi Tipe LCD | `LCD_TYPE` | `18` | `HIGH` = Non-Touchscreen, `LOW` = Touchscreen |

---

## Library & Konfigurasi Build

### 1. Library yang Dibutuhkan
- **Built-in ESP32 Arduino Core:** `WiFi`, `WiFiClientSecure`, `WebServer`, `LittleFS`, `Preferences`, `SPI`, `time`
- **Library Eksternal (Arduino Library Manager):**
  - `TFT_eSPI` (Bodmer)
  - `TJpg_Decoder` (Bodmer)
  - `PubSubClient` (Nick O'Leary)
  - `ArduinoJson` (v7)
  - `ESP8266Audio` (`AudioGeneratorMP3`, `AudioOutputI2S`, `AudioFileSourceLittleFS`)

### 2. Konfigurasi `User_Setup.h` (`TFT_eSPI`)
Sesuaikan file `User_Setup.h` pada folder library `TFT_eSPI` agar menggunakan driver dan pin berikut:
```cpp
#define ILI9341_DRIVER
#define TFT_RGB_ORDER TFT_BGR
#define TFT_WIDTH 240
#define TFT_HEIGHT 320
#define TFT_INVERSION_OFF

#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCLK 11
#define TFT_CS 47
#define TFT_DC 14
#define TFT_RST 21
#define TOUCH_CS 9

#define SPI_FREQUENCY 40000000
#define SPI_READ_FREQUENCY 20000000
#define SPI_TOUCH_FREQUENCY 2500000
#define USE_HSPI_PORT
```
> Jangan aktifkan `TFT_BL` di `User_Setup.h` karena backlight (`TFT_LED` GPIO 10) dikontrol via PWM di `lcd_control.cpp`.

### 3. Partisi Flash & Cara Buka di Arduino IDE
- Buka file [src/src.ino](src/src.ino) di Arduino IDE.
- Atur skema partisi flash dengan ruang LittleFS memadai (misalnya `partitions.csv` lokal dengan `littlefs` sebesar `0xCEB000` / ~12.9 MB) sebelum compile dan upload.

---

## Integrasi MQTT Dinamis (QrisPay)

### 1. Parameter Koneksi ([src/config.h](src/config.h) & [src/mqtt_client.cpp](src/mqtt_client.cpp))
- **Protocol:** `mqtts` (MQTT over TLS)
- **Host / Port:** `qris.insidestudio.id:8883`
- **Sertifikat CA:** Let's Encrypt **ISRG Root X1** + **ISRG Root X2** (tertanam di `QRISPAY_CA_CERT`)
- **Sinkronisasi Waktu:** Wajib tersinkronisasi NTP (`time(nullptr) >= 1700000000`, timezone `WITA = UTC+8`) sebelum koneksi TLS dijalankan
- **Sesi & Buffer:** `cleanSession = false`, `keepAlive = 30` detik, `bufferSize = 2048` byte, subscribe **QoS 1**

> **Catatan Perangkat Ganda:** Satu perangkat harus memakai `MQTT_USER` dan `MQTT_CLIENT` unik (mis. `esp1`, `esp2`). Dua perangkat dengan Client ID yang sama akan saling memutus koneksi di broker.

### 2. Topik & Format Payload

#### a. Menampilkan QR Dinamis — `qrispay/devices/esp1/qr`
```json
{
  "event": "qr",
  "reference": "QD2612152EC84CC4FF",
  "order_id": "TEST-001",
  "amount": 1000,
  "total_pay": 1000,
  "expires_at": "2026-12-15T11:44:36.000Z",
  "qr_string": "000201010212..."
}
```
- **Perilaku:** ESP32 memvalidasi `qr_string` dan `expires_at` (format ISO-8601 UTC). Jika belum kedaluwarsa, QR Code di-generate lokal dan ditampilkan pada layar beserta nominal (`total_pay` atau `amount`), `order_id`, serta sisa waktu (`mm:ss`).

#### b. Notifikasi Pembayaran Berhasil — `qrispay/devices/esp1/paid`
```json
{
  "event": "paid",
  "reference": "QD261215E0B1CC3F96",
  "order_id": "TEST-001",
  "amount": 1000,
  "total_pay": 1000,
  "paid_at": "2026-12-15T11:45:32.000Z"
}
```
- **Perilaku:** ESP32 langsung menghapus QR dinamis (`clear_dynamic_qr()`), kembali ke layar idle (`/qris.jpg`), dan memutar audio nominal (`play_payment_success(nominal)`).

#### c. Pembatalan / Kedaluwarsa dari Server — `qrispay/devices/esp1/expired`
- **Perilaku:** ESP32 langsung menghapus QR dinamis dan kembali ke layar idle. Selain event ini, layar juga memiliki pengecekan kedaluwarsa lokal berdasarkan `expires_at`.

---

## Panduan File Audio MP3 di LittleFS

File `.mp3` (**CBR, Mono**) disimpan di root `/` LittleFS agar pembacaan nominal berjalan lancar:

- **Angka dasar:** `1.mp3` s/d `9.mp3`
- **Belasan & Puluhan:** `10.mp3` (*Sepuluh*), `11.mp3` (*Sebelas*), `belas.mp3`, `puluh.mp3`
- **Ratusan & Ribuan:** `100.mp3` (*Seratus*), `ratus.mp3`, `1000.mp3` (*Seribu*), `ribu.mp3`
- **Skala Besar:** `juta.mp3`, `miliar.mp3`, `triliun.mp3`
- **Pembuka & Penutup:** `sukses.mp3` (*Pembayaran berhasil*), `rupiah.mp3` (*Rupiah*)

---

## Web Server Lokal (Upload Gambar & Audio)

Web server berjalan **on-demand** hanya saat menu **Upload Barcode** dibuka di layar LCD (mencegah pemakaian memori/CPU berlebih saat idle):

1. Tekan tombol `BACK` dari layar utama untuk masuk ke **Main Menu**.
2. Pilih **Upload Barcode** untuk menyalakan HTTP server pada IP lokal ESP32 (port `80`).
3. Akses melalui browser di jaringan WiFi yang sama:
   - `http://<IP_ESP32>/` — Upload gambar idle/logo/QR statis (`/qris.jpg`). Halaman web otomatis melakukan auto-crop margin putih dan resize tajam ke `240×320`.
   - `http://<IP_ESP32>/audio` — Upload, lihat daftar (`/api/mp3_list`), dan hapus file `.mp3` (`/delete`).
4. Keluar dari menu **Upload Barcode** akan otomatis menghentikan web server (`stop_web_server()`).
