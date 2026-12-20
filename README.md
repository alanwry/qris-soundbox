<div align="center">

# QRIS Sound Box (`FW V1.0.0`)

Perangkat **QRIS Dinamis & Notifikasi Suara Pembayaran** berbasis **ESP32**, layar **TFT 240×320 (ILI9341)**, speaker **I2S (`MAX98357A`)**, dan **MQTT over TLS** ke server **QrisPay**.

![Platform](https://img.shields.io/badge/Platform-ESP32%20%2F%20Arduino-00979D?style=for-the-badge&logo=espressif&logoColor=white)
![Display](https://img.shields.io/badge/Display-TFT%20240x320%20ILI9341-2563EB?style=for-the-badge)
![Protocol](https://img.shields.io/badge/MQTT-TLS%208883%20%7C%20QoS%201-10B981?style=for-the-badge)
![Audio](https://img.shields.io/badge/Audio-I2S%20MAX98357A%20MP3-F59E0B?style=for-the-badge)
![Hardware](https://img.shields.io/badge/Hardware-KiCad%20PCB-314CB0?style=for-the-badge&logo=kicad&logoColor=white)

</div>

---

> [!IMPORTANT]
> **Quick Start:** Sebelum compile di Arduino IDE, salin [`src/secrets.example.h`](src/secrets.example.h) menjadi `src/secrets.h` dan isi kredensial broker MQTT Anda. File `src/secrets.h` dan `src/partitions.csv` otomatis diabaikan oleh [`.gitignore`](.gitignore).

---

## Ringkasan Fitur

- **QRIS Dinamis On-Device:** Mengubah `qr_string` dari MQTT langsung menjadi QR Code tajam di ESP32 (`qrcode_gen`, Versi `1..20`, hingga `858` byte) lengkap dengan nominal `Rp` dan hitung mundur `expires_at`.
- **Auto-Idle & Fallback Statis:** Saat transaksi selesai (`paid`) atau kedaluwarsa (`expired` / melewati `expires_at`), layar otomatis kembali menampilkan `/qris.jpg` (logo toko atau QR statis).
- **Text-to-Speech Nominal:** Memutar suara konfirmasi pembayaran berbahasa Indonesia hingga skala **triliunan** dari file `.mp3` di LittleFS.
- **Multi-Task FreeRTOS Anti-Blocking:** Audio I2S, polling tombol/LED/buzzer, render LCD + Web Server + OTA, dan TLS MQTT berjalan di task terpisah sehingga layar & tombol tidak macet saat proses handshake/reconnect.
- **Web Portal Lokal On-Demand:** Unggah gambar idle `/qris.jpg` (auto-crop & resize presisi `240×320`) serta kelola file audio `.mp3` langsung lewat browser.
- **Update Firmware OTA (Arduino IDE):** Mode tunggu `ArduinoOTA` on-demand lewat menu **Update Firmware** dengan **OTA Password** acak 6 digit per sesi, animasi loading transfer `0%–100%`, reset otomatis setelah selesai, serta pelacakan kenaikan versi firmware di NVS.

---

## Daftar Isi

- [Arsitektur & Alur Kerja](#arsitektur--alur-kerja)
- [Susunan Folder & Modul](#susunan-folder--modul)
- [Spesifikasi Hardware & Mapping Pin](#spesifikasi-hardware--mapping-pin)
- [Arsitektur FreeRTOS & Sinkronisasi](#arsitektur-freertos--sinkronisasi)
- [Integrasi MQTT Dinamis (QrisPay)](#integrasi-mqtt-dinamis-qrispay)
- [Antarmuka Pengguna (LCD State Machine)](#antarmuka-pengguna-lcd-state-machine)
- [Sistem Audio TTS (LittleFS MP3)](#sistem-audio-tts-littlefs-mp3)
- [Web Portal Upload Lokal (On-Demand)](#web-portal-upload-lokal-on-demand)
- [Update Firmware OTA (Arduino IDE)](#update-firmware-ota-arduino-ide)
- [Panduan Setup, Build & Upload](#panduan-setup-build--upload)
- [Troubleshooting & Catatan Developer](#troubleshooting--catatan-developer)

---

## Arsitektur & Alur Kerja

```mermaid
flowchart LR
    S["Server QrisPay"] -->|"MQTT TLS :8883"| M["TaskMqttCode (Core 1)"]
    M -->|"event: qr"| Q["qrcode_gen (On-Device QR)"]
    M -->|"event: paid"| A["TaskAudioCode (Core 0)"]
    M -->|"event: expired"| U["TaskNetworkCode (Core 1)"]
    Q --> U
    U -->|"SPI + spi_mutex"| TFT["LCD TFT 240x320 (ILI9341)"]
    A -->|"I2S + LittleFS"| SPK["MAX98357A Speaker"]
    HW["TaskHardwareCode (Core 0)"] -->|"GPIO / Touch"| U
```

### Siklus Transaksi QRIS Dinamis

```mermaid
sequenceDiagram
    participant Server as Broker MQTT QrisPay
    participant ESP as ESP32 Sound Box
    participant LCD as Layar TFT 240x320
    participant Audio as Speaker I2S

    ESP->>Server: Connect TLS (ISRG Root X1+X2, cleanSession=false)
    ESP->>Server: Subscribe QoS 1 (/qr, /paid, /expired)
    Server-->>ESP: qrispay/devices/esp1/qr (qr_string, amount, expires_at)
    ESP->>LCD: Generate QR lokal + tampilkan nominal & countdown mm:ss
    alt Pembayaran Berhasil
        Server-->>ESP: qrispay/devices/esp1/paid (amount / total_pay)
        ESP->>LCD: Tampilkan popup PEMBAYARAN BERHASIL + alasan selama audio aktif
        ESP->>Audio: Putar notif.mp3 -> sukses.mp3 + terbilang nominal + rupiah.mp3
        ESP->>LCD: Audio selesai -> kembali ke /qris.jpg (idle)
    else Kedaluwarsa / Gagal (Server / Timer Lokal)
        Server-->>ESP: qrispay/devices/esp1/expired (atau waktu >= expires_at)
        ESP->>LCD: Tampilkan popup PEMBAYARAN GAGAL + alasan (Waktu QR Habis / alasan server)
        ESP->>Audio: Putar expired.mp3 (atau nada buzzer)
        ESP->>LCD: Selesai -> kembali ke /qris.jpg (idle)
    end
```

---

## Susunan Folder & Modul

```text
Qris Soundbox/
├── .gitignore
├── README.md
├── audio/
│   └── (*.mp3 paket audio TTS & chime siap upload ke LittleFS)
├── hardware/
│   ├── Qris soundbox.kicad_pcb
│   ├── Qris soundbox.kicad_pro
│   └── Qris soundbox.kicad_sch
└── src/
    ├── src.ino
    ├── config.h
    ├── secrets.example.h
    ├── audio_control.h / audio_control.cpp
    ├── button_control.h / button_control.cpp
    ├── buzzer_control.h / buzzer_control.cpp
    ├── env_info.h / env_info.cpp
    ├── lcd_control.h / lcd_control.cpp
    ├── led_control.h / led_control.cpp
    ├── mqtt_client.h / mqtt_client.cpp
    ├── ota_control.h / ota_control.cpp
    ├── qrcode_gen.h / qrcode_gen.cpp
    └── web_server.h / web_server.cpp
```

> **File Lokal (Diabaikan oleh `.gitignore`):**
> `src/secrets.h` (kredensial MQTT), `src/partitions.csv` (tabel partisi flash), dan `hardware/*.kicad_prl` tidak ikut di-push ke repositori remote.

### Rincian Tanggung Jawab Modul

| Folder / File | Tanggung Jawab Utama |
|---|---|
| [`hardware/`](hardware/) | Skematik, layout PCB, dan proyek KiCad perangkat keras QRIS Sound Box |
| [`src/src.ino`](src/src.ino) | Entry point `setup()`, mount & auto-format LittleFS saat gagal, inisialisasi LCD/Audio/WiFi/MQTT, auto-reconnect WiFi non-blocking, serta pembuatan 4 task FreeRTOS |
| [`src/config.h`](src/config.h) | Base versi firmware (`V1.0.0`), definisi topik MQTT, konfigurasi `ArduinoOTA` (`OTA_HOSTNAME`, `OTA_PIN_LENGTH`, `OTA_PORT`), mapping pin GPIO, dan referensi audio |
| [`src/secrets.example.h`](src/secrets.example.h) | Template kredensial broker MQTT (`MQTT_SERVER`, `MQTT_PORT`, `MQTT_USER`, `MQTT_PASS`, `MQTT_CLIENT`); salin ke `src/secrets.h` |
| [`src/mqtt_client.h`](src/mqtt_client.h) / [`src/mqtt_client.cpp`](src/mqtt_client.cpp) | Manajemen TLS `WiFiClientSecure` (CA ISRG Root X1 + X2), sinkronisasi NTP, parser ISO-8601 UTC, subscribe QoS 1, dan jeda otomatis saat mode OTA aktif |
| [`src/ota_control.h`](src/ota_control.h) / [`src/ota_control.cpp`](src/ota_control.cpp) | Layanan `ArduinoOTA` on-demand (`port 3232`), generator PIN acak 6 digit per sesi, animasi progress/notice error non-blocking, dan auto-increment versi OTA di NVS (`fw_meta`) |
| [`src/env_info.h`](src/env_info.h) / [`src/env_info.cpp`](src/env_info.cpp) | Pengambil lokasi perkiraan (kecamatan via `ip-api.com` + `BigDataCloud`) dan suhu saat ini (`Open-Meteo`) secara background di `TaskMqttCode` |
| [`src/lcd_control.h`](src/lcd_control.h) / [`src/lcd_control.cpp`](src/lcd_control.cpp) | State machine UI (`ui_state` `0..9`), keyboard grid visual `7×4`, layar OTA tunggu/transfer, rendering QR dinamis on-device, dekode `/qris.jpg`, kontrol backlight PWM |
| [`src/qrcode_gen.h`](src/qrcode_gen.h) / [`src/qrcode_gen.cpp`](src/qrcode_gen.cpp) | Encoder QR Code ISO/IEC 18004 mandiri (Byte mode, ECC Level L, Versi `1..20` hingga `858` byte) tanpa dependensi eksternal |
| [`src/audio_control.h`](src/audio_control.h) / [`src/audio_control.cpp`](src/audio_control.cpp) | Driver I2S `MAX98357A`, antrean playlist thread-safe (`audioMutex`), kontrol gain/volume, dan konversi nominal ke antrean MP3 |
| [`src/button_control.h`](src/button_control.h) / [`src/button_control.cpp`](src/button_control.cpp) | Pembacaan tombol fisik (`INPUT_PULLUP`) atau zona sentuh virtual `tft.getTouch()`, mendukung fast-scroll (`>= 500 ms`) & long-press (`>= 2000 ms`) |
| [`src/buzzer_control.h`](src/buzzer_control.h) / [`src/buzzer_control.cpp`](src/buzzer_control.cpp) | Nada buzzer non-blocking (`boot`, `upload`, `keybeep`) dan nada blocking saat factory reset |
| [`src/led_control.h`](src/led_control.h) / [`src/led_control.cpp`](src/led_control.cpp) | Indikator status sistem: `LED_RUN` (heartbeat cepat 100 ms), `LED_NET` (koneksi WiFi), dan `LED_DAT` (aktivitas pemutaran audio) |
| [`src/web_server.h`](src/web_server.h) / [`src/web_server.cpp`](src/web_server.cpp) | Web server HTTP on-demand (`port 80`) untuk upload gambar idle `/qris.jpg` (auto-crop & resize tajam) dan manajemen file `.mp3` |

---

## Spesifikasi Hardware & Mapping Pin

### Deteksi Varian Layar Otomatis
Saat boot di `src/src.ino`, pin `LCD_TYPE` (**GPIO 18**) dibaca sebagai `INPUT_PULLUP`:
- **`HIGH`** → Mode **Non-Touchscreen** (tombol fisik aktif di `TaskHardwareCode`).
- **`LOW`** → Mode **Touchscreen** (tombol fisik dinonaktifkan).

> **Catatan Implementasi:** Pada `TaskHardwareCode` di [`src/src.ino`](src/src.ino), pemanggilan `update_buttons()` saat ini dibatasi oleh kondisi `if (!is_touchscreen)`. Jika hardware touchscreen penuh akan diaktifkan, panggil pembacaan sentuh atau aktifkan `update_buttons()` untuk kedua mode sesuai kebutuhan kalibrasi `TOUCH_CS`.

### Tabel Mapping GPIO ([`src/config.h`](src/config.h))

| Sub-sistem | Konstanta | GPIO | Keterangan |
|---|---|---|---|
| **TFT Display (SPI)** | `TFT_MISO` / `TFT_MOSI` / `TFT_SCK` | `12` / `13` / `11` | Bus HSPI (`40 MHz`) |
| **TFT Control** | `TFT_DC` / `TFT_RST` / `TFT_CS` | `14` / `21` / `47` | Driver IC **ILI9341** (`240×320`) |
| **TFT Backlight** | `TFT_LED` | `10` | PWM `5 kHz`, resolusi `8-bit` (`0..255`) |
| **Touchscreen (SPI)** | `T_CS` / `T_IRQ` | `9` / `3` | Pin kontroler sentuh pada PCB |
| **Deteksi Hardware** | `LCD_TYPE` | `18` | `HIGH` = Tombol fisik, `LOW` = Touchscreen |
| **Tombol Fisik** | `BTN_BACK` / `BTN_DOWN` / `BTN_UP` / `BTN_OK` | `7` / `15` / `16` / `17` | Aktif `LOW` (`INPUT_PULLUP`) |
| **Audio I2S (`MAX98357A`)** | `I2S_DIN` / `I2S_BCLK` / `I2S_LRCLK` | `4` / `5` / `6` | Output mono/I2S DAC |
| **Buzzer** | `BUZ_PIN` | `2` | Output `tone()` |
| **LED Indikator** | `LED_RUN_PIN` / `LED_NET_PIN` / `LED_DAT_PIN` | `40` / `41` / `42` | Heartbeat / WiFi / Audio |

---

## Arsitektur FreeRTOS & Sinkronisasi

Firmware dirancang **non-blocking** dengan memisahkan beban real-time (audio I2S), perangkat keras, UI/HTTP, dan jaringan TLS ke 4 task FreeRTOS pada dua core ESP32:

| Task | Core | Prioritas | Stack | Periode Loop | Tanggung Jawab |
|---|---|---|---|---|---|
| `TaskAudioCode` | Core 0 | `3` (Tertinggi) | `8192` | `2 ms` | Menguras buffer dekoder MP3 (`audio_loop()`) agar audio tidak putus |
| `TaskHardwareCode` | Core 0 | `2` | `4096` | `15 ms` | Update LED (`100 ms` blink), state machine buzzer, dan polling tombol fisik |
| `TaskNetworkCode` | Core 1 | `2` | `8192` | `20 ms` | Menangani `web_server_loop()`, `ota_loop()`, `check_wifi_reconnect()` (tiap `25 dtk`), dan `update_ui()` |
| `TaskMqttCode` | Core 1 | `1` (Terendah) | `12288` | `20 ms` | Menjalankan `mqtt_loop()` dan handshake TLS secara terisolasi agar UI tidak freeze |

### Mekanisme Thread-Safety
- **`spi_mutex`** (`SemaphoreHandle_t`): Mengamankan akses bus SPI saat menggambar LCD dan membaca sentuh.
- **`audioMutex`** (`SemaphoreHandle_t`): Mengamankan antrean `playlist` antara `TaskMqttCode` (penambah antrean) dan `TaskAudioCode` (pemutar).
- **`qr_mux`** (`portMUX_TYPE`): Spinlock untuk membaca/menulis data QR dinamis (`dyn_qr_str`, `dyn_qr_amount`, `dyn_order_id`, `dyn_qr_expires`) antara `TaskMqttCode` dan `TaskNetworkCode`.
- **`mqtt_connected_flag`** (`volatile bool`): Status koneksi MQTT di-cache oleh `TaskMqttCode` sehingga `update_ui()` tidak mengakses objek `PubSubClient` lintas-task.

---

## Integrasi MQTT Dinamis (QrisPay)

### Parameter Koneksi
- **Protokol:** `mqtts` (MQTT over TLS, port `8883`)
- **CA Certificate:** Root CA Let's Encrypt **ISRG Root X1** + **ISRG Root X2** tertanam di `QRISPAY_CA_CERT` ([`src/mqtt_client.cpp`](src/mqtt_client.cpp))
- **Prasyarat TLS:** Jam sistem wajib tersinkronisasi NTP (`time(nullptr) >= 1700000000`, dikonfigurasi ke `WITA / UTC+8` via `pool.ntp.org` & `time.nist.gov`)
- **Sesi & Buffer:** `cleanSession = false`, `keepAlive = 30s`, `bufferSize = 2048 bytes`, retry reconnect tiap `15 detik`
- **Identitas Perangkat:** Setiap perangkat **wajib** memakai `MQTT_USER` dan `MQTT_CLIENT` unik (mis. `esp1`, `esp2`). Client ID kembar akan saling memutus koneksi di broker.

### Kontrak Topik & Payload (Subscribe QoS 1)

#### 1. Tampilkan QR Dinamis — `qrispay/devices/esp1/qr`
```json
{
  "event": "qr",
  "reference": "QD2612152EC84CC4FF",
  "order_id": "TEST-001",
  "amount": 1000,
  "total_pay": 1000,
  "expires_at": "2026-12-15T11:44:36.000Z",
  "qr_string": "00020101021226610014COM.GO-JEK.WWW01189360091437365153000210G7365153000303UMI51440014ID.CO.QRIS.WWW0215ID10265746437590303UMI520489995303360540410005802ID5923Jalan Digital Indonesia6007MATARAM61058351162070703A0163040695"
}
```
- **Nominal:** Membaca `total_pay` (prioritas pertama) atau `amount`.
- **Masa Berlaku:** `expires_at` (ISO-8601 UTC) dikonversi ke epoch UNIX via `parse_iso8601_utc()`. Jika sudah lewat saat diterima, pesan diabaikan; jika valid, footer menampilkan `order_id | mm:ss`.
- **Rendering:** `qr_string` di-encode lokal oleh `qrcode_generate()` (maks. 858 karakter) dan digambar penuh dengan skala integer tajam di atas latar putih `TFT_WHITE`.

#### 2. Notifikasi Pembayaran Berhasil — `qrispay/devices/esp1/paid`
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
- Menghapus QR dinamis aktif (`clear_dynamic_qr()`), mengembalikan layar ke state `0` (idle `/qris.jpg`), dan memanggil `play_payment_success(nominal)` jika `nominal > 0` (`amount` atau `total_pay`).

#### 3. Kedaluwarsa dari Server — `qrispay/devices/esp1/expired`
- Menghapus QR dinamis aktif dan mengembalikan layar ke tampilan idle. Selain dari topik ini, `update_ui()` juga otomatis menutup QR begitu `time(nullptr) >= expires_at`.

> **Pengembangan Multi-Device:** Untuk mengganti ID perangkat (misal ke `esp2`), sesuaikan `MQTT_USER` & `MQTT_CLIENT` di `src/secrets.h` serta topik `MQTT_TOPIC_QR`, `MQTT_TOPIC_PAID`, dan `MQTT_TOPIC_EXPIRED` di [`src/config.h`](src/config.h).

---

## Antarmuka Pengguna (LCD State Machine)

Navigasi menu dikelola pada [`src/lcd_control.cpp`](src/lcd_control.cpp) dan disimpan permanen di NVS (`Preferences` namespace `"settings"`):

| `ui_state` | Halaman | Kontrol & Fungsi |
|---|---|---|
| `0` | **Idle / QRIS** | Menampilkan QR dinamis (jika aktif), atau `/qris.jpg` (logo/barcode idle), atau pesan `"No QRIS Barcode"`. Saat idle tekan `BACK` untuk masuk Main Menu; saat QR pembayaran aktif semua tombol dikunci hingga selesai / kedaluwarsa |
| `1` | **Main Menu** | `UP`/`DOWN` memilih 7 menu (`WiFi Settings`, `Speaker Volume`, `Display Brightness`, `Upload Barcode`, `Device Status`, `Update Firmware`, `System Reset`), `OK` membuka menu, `BACK` kembali ke layar QRIS |
| `2` | **WiFi Networks** | Scan WiFi asinkron (`WiFi.scanNetworks(true)`). `OK` menghubungkan SSID tersimpan / membuka keyboard / popup disconnect (tetap di daftar SSID saat connect maupun disconnect) |
| `3` | **Password Keyboard** | Keyboard grid visual `7×4` dengan 3 tab (`abc`, `ABC`, `123/#`) & 4 tombol aksi (`Mode`, `SPC`, `DEL`, `JOIN`). `UP`/`DOWN` pindah tombol (tahan ≥ 500 ms untuk fast scroll `110 ms`), `OK` ketik/pilih aksi, `BACK` hapus karakter, **tahan `OK` 2 dtk** untuk `JOIN` langsung |
| `4` | **Display Brightness** | `UP`/`DOWN` ubah kecerahan PWM (`5..255`, step `25`), `BACK` simpan ke NVS & keluar |
| `5` | **System Reset** | `OK` memutar nada reset, menghapus NVS namespace `"settings"` (`prefs.clear()`), kredensial Wi-Fi driver (`WiFi.disconnect(true, true)`), serta `/qris.jpg`, lalu `ESP.restart()` |
| `6` | **Upload Barcode** | Mengaktifkan web server HTTP (`start_web_server()`) dan menampilkan IP ESP32. Keluar (`BACK`) otomatis mematikan server |
| `7` | **Speaker Volume** | `UP`/`DOWN` ubah volume (`0..100%`, step `10%`), `BACK` simpan ke NVS & keluar |
| `8` | **Device Status** | Menampilkan Device ID, FW Version (otomatis bertambah per OTA sukses dari NVS `"fw_meta"`), status MQTT Broker, QRIS Type (`Dynamic QRIS`), Date (`dd-mm-yyyy`), Location (kecamatan via IP geolocation), dan Temp (`°C` dari Open-Meteo), atau `"No Data"` saat offline |
| `9` | **Update Firmware** | Mengaktifkan `ArduinoOTA` on-demand (`qris-soundbox.local:3232`) dengan animasi `Waiting Packet...` & **OTA Password** acak 6 digit; saat paket masuk menampilkan loading transfer `0%–100%` lalu restart otomatis |

---

## Sistem Audio TTS (LittleFS MP3)

Engine audio di [`src/audio_control.cpp`](src/audio_control.cpp) menyusun kalimat pembayaran secara rekursif hingga skala **triliunan** (`uint64_t`) dengan urutan:
`notif.mp3` *(chime, opsional)* → `sukses.mp3` → `<terbilang nominal>` → `rupiah.mp3`

File `.mp3` siap pakai (suara neural Bahasa Indonesia **CBR Mono 44.1 kHz 64 kbps** + nada chime `notif.mp3` & `expired.mp3`) tersedia di folder [`audio/`](audio/) untuk langsung diunggah melalui halaman `/audio`.

### Daftar File Wajib di Root `/` LittleFS
Pastikan seluruh file berformat **MP3 (CBR, Mono)** dan berukuran > 100 byte:

| Kategori | Nama File di LittleFS |
|---|---|
| **Angka Dasar** | `1.mp3`, `2.mp3`, `3.mp3`, `4.mp3`, `5.mp3`, `6.mp3`, `7.mp3`, `8.mp3`, `9.mp3` |
| **Belasan & Puluhan** | `10.mp3` (*Sepuluh*), `11.mp3` (*Sebelas*), `belas.mp3`, `puluh.mp3` |
| **Ratusan & Ribuan** | `100.mp3` (*Seratus*), `ratus.mp3`, `1000.mp3` (*Seribu*), `ribu.mp3` |
| **Skala Besar** | `juta.mp3`, `miliar.mp3`, `triliun.mp3` |
| **Pembuka & Penutup** | `sukses.mp3` (*Pembayaran berhasil*), `rupiah.mp3` (*Rupiah*) |
| **Chime & Gagal (Opsional)** | `notif.mp3` (*nada notif sebelum suara manusia*), `expired.mp3` (*Pembayaran gagal, waktu telah habis*) |

> **Contoh:** Nominal `150000` memutar antrean `/notif.mp3` → `/sukses.mp3` → `/100.mp3` → `/5.mp3` → `/puluh.mp3` → `/ribu.mp3` → `/rupiah.mp3`. Selama antrean audio aktif, layar menampilkan popup hasil pembayaran dan baru kembali ke `/qris.jpg` setelah audio selesai.

---

## Web Portal Upload Lokal (On-Demand)

Web server berjalan di port `80` **hanya saat pengguna berada di menu Upload Barcode (`ui_state == 6`)** dan berjalan **100% offline** tanpa ketergantungan CDN eksternal:

| Method & Endpoint | Fungsi |
|---|---|
| `GET /` | Halaman upload gambar QR/logo statis (`/qris.jpg`). Browser otomatis melakukan auto-crop margin putih, menjaga quiet-zone `4px`, dan mengekspor JPG `240×320` tanpa blur (`imageSmoothingEnabled = false`) — maks. `5.0 MB` sebelum konversi |
| `GET /audio` | Halaman manajemen file `.mp3` di LittleFS (upload maks. `1.3 MB` per file) |
| `GET /api/mp3_list` | Mengembalikan tabel HTML daftar seluruh file `.mp3` dan ukurannya di LittleFS |
| `POST /upload_jpg` | Menyimpan gambar yang diunggah langsung ke `/qris.jpg` di LittleFS dan memicu redraw ke state `0` |
| `POST /upload_mp3` | Memvalidasi ekstensi `.mp3`, menyimpan ke LittleFS, dan membunyikan `play_upload_sound()` |
| `DELETE /delete?file=<nama>` | Menghapus file `.mp3` tertentu dari LittleFS (ekstensi non-`.mp3` ditolak) |

---

## Update Firmware OTA (Arduino IDE)

Perangkat mendukung pembaruan firmware nirkabel via **ArduinoOTA** pada jaringan Wi-Fi lokal yang sama (`port 3232`):

1. **Masuk Mode Tunggu OTA:** Pada perangkat, tekan `BACK` → buka menu **Update Firmware** (di bawah `Device Status` dan di atas `System Reset`). Layar akan menampilkan animasi `Waiting Packet...`, `Host` (`qris-soundbox.local`), `IP:3232`, serta **OTA Password** acak 6 digit (berubah setiap kali masuk menu).
2. **Upload dari Arduino IDE:** Pastikan PC dan Sound Box terhubung ke Wi-Fi yang sama, lalu pilih **Tools → Port → Network ports (`qris-soundbox` / IP perangkat)** dan klik **Upload**.
3. **Transfer & Auto-Reset:** Saat paket masuk, layar menampilkan animasi loading & progress bar `0%–100%`, menaikkan patch versi firmware di NVS (`V1.0.0 → V1.0.1 → V1.0.2`), lalu mereset perangkat otomatis setelah `100%`.
4. **Jika Gagal / Salah Password:** Arduino IDE menyimpan *cache* password dari upload sebelumnya, sehingga pada sesi baru klik Upload ke-1 bisa memicu `Wrong Password!`. Perangkat otomatis tetap siaga di mode tunggu OTA tanpa perlu menekan tombol Retry di alat — cukup klik **Upload** ulang di Arduino IDE lalu masukkan **OTA Password** yang tampil di layar.

---

## Panduan Setup, Build & Upload

### 1. Prasyarat Software & Library
- **Arduino IDE** + **ESP32 Board Package**
- **Library Manager:**
  - `TFT_eSPI` (Bodmer)
  - `TJpg_Decoder` (Bodmer)
  - `PubSubClient` (Nick O'Leary)
  - `ArduinoJson` (v7)
  - `ESP8266Audio` (`AudioGeneratorMP3`, `AudioOutputI2S`, `AudioFileSourceLittleFS`)

### 2. Konfigurasi `User_Setup.h` (`TFT_eSPI`)
Edit file `User_Setup.h` di dalam folder instalasi library `TFT_eSPI`:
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
> Jangan mendefinisikan `TFT_BL` di `User_Setup.h` karena kontrol PWM backlight dikelola di `src/lcd_control.cpp`.

### 3. Setup Kredensial Lokal
Salin template kredensial sebelum compile:
```powershell
Copy-Item src\secrets.example.h src\secrets.h
```
Lalu isi `MQTT_SERVER`, `MQTT_PORT`, `MQTT_USER`, `MQTT_PASS`, dan `MQTT_CLIENT` pada `src/secrets.h`.

### 4. Partisi Flash & Compile
1. Buka [`src/src.ino`](src/src.ino) di Arduino IDE dan pilih **Tools → Partition Scheme → Custom**.
2. Pastikan skema partisi `src/partitions.csv` memiliki slot dual-OTA agar mendukung ArduinoOTA (pada unit pengembangan digunakan 16 MB flash dengan `app0 (ota_0) = 0x300000` / 3 MB, `app1 (ota_1) = 0x300000` / 3 MB, dan `spiffs (littlefs) = 0x9EB000` / ~9.9 MB).
3. Untuk flash pertama kali (atau setiap mengubah `partitions.csv`), compile & upload via kabel USB; saat boot pertama `src/src.ino` otomatis memformat partisi LittleFS jika belum terformat. Setelah itu hubungkan WiFi melalui menu LCD dan unggah file audio `.mp3` melalui `http://<IP_ESP32>/audio`. Upload firmware berikutnya cukup lewat **Update Firmware (OTA)**.

---

## Troubleshooting & Catatan Developer

| Gejala / Log Serial | Kemungkinan Penyebab | Solusi |
|---|---|---|
| Layar TFT putih polos | Driver atau pin di `User_Setup.h` `TFT_eSPI` tidak cocok dengan hardware (`ST7789` vs `ILI9341`) | Pastikan `#define ILI9341_DRIVER` aktif dan seluruh pin SPI sesuai `src/config.h` |
| `[MQTT] Menunggu sinkronisasi waktu NTP...` | Belum tersambung internet atau port NTP UDP `123` terblokir | Pastikan WiFi memiliki akses internet ke `pool.ntp.org` / `time.nist.gov` |
| `[MQTT] Gagal konek, state=-2` | Jam belum sinkron, sertifikat CA tidak cocok, atau port `8883` terblokir | Cek koneksi internet/firewall dan verifikasi CA ISRG Root X1/X2 di `src/mqtt_client.cpp` |
| `[MQTT] Gagal konek, state=4` / `5` | `MQTT_USER`/`MQTT_PASS` salah atau belum terdaftar di ACL broker | Periksa `src/secrets.h` dan konfirmasi hak akses ke tim backend |
| Konek MQTT tapi pesan tidak masuk | ACL subscribe topik `/qr`, `/paid`, `/expired` belum diizinkan, atau Client ID bentrok | Pastikan user `esp1` punya izin **read/subscribe** ketiga topik dan tidak ada perangkat lain memakai `Client ID` sama |
| WiFi gagal tersambung terus-menerus | Router menggunakan band `5 GHz` atau SSID/password salah | ESP32 hanya mendukung WiFi **2.4 GHz**; cek kode status pada log `[WIFI] Belum terhubung (status=...)` |
| Audio tidak bersuara | File `.mp3` belum diunggah ke LittleFS atau format bukan CBR/Mono | Buka menu **Upload Barcode** lalu unggah seluruh file MP3 wajib lewat `/audio` |
| `LittleFS Mount Failed` / `Corrupted dir pair` | Partisi LittleFS baru/bergeser offset setelah ganti `partitions.csv` | Firmware sekarang otomatis memformat LittleFS saat gagal mount; unggah ulang file `.mp3` dan `/qris.jpg` sekali setelah ganti tabel partisi |
| `Unexpected response from device: '448'` saat OTA | Balasan ukuran chunk terakhir (`448` byte) terbaca sebelum `"OK"` selesai verifikasi MD5 | Normal selama baris berikutnya di IDE menjadi `'OK'` / `Success` dan perangkat restart |
| `No OTA Partition` saat upload OTA | Board masih memakai tabel partisi single-`factory` | Flash 1× lewat kabel USB dengan `Partition Scheme: Custom` berisi `ota_0` dan `ota_1` |
