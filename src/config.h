#ifndef CONFIG_H
#define CONFIG_H

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
extern SemaphoreHandle_t spi_mutex;

#define FW_VERSION "V1.0.0"

// --- KONFIGURASI BROKER QRISPAY ---
// Untuk menjaga privasi, simpan kredensial asli di file "secrets.h" (lihat secrets.example.h)
#if __has_include("secrets.h")
#include "secrets.h"
#else
static const char* MQTT_SERVER = "your-broker.example.com";
static const int MQTT_PORT = 8883;
static const char* MQTT_USER = "your_mqtt_user";
static const char* MQTT_PASS = "your_mqtt_password";
static const char* MQTT_CLIENT = "your_client_id";
#endif
static const char* MQTT_TOPIC_QR = "qrispay/devices/esp1/qr";
static const char* MQTT_TOPIC_PAID = "qrispay/devices/esp1/paid";
static const char* MQTT_TOPIC_EXPIRED = "qrispay/devices/esp1/expired";

// --- KONFIGURASI OTA (Arduino IDE Network Upload) ---
#ifndef OTA_HOSTNAME
#define OTA_HOSTNAME "qris-soundbox"
#endif
#define OTA_PIN_LENGTH 6
#define OTA_PORT 3232

#define BUZ_PIN 2
#define LED_RUN_PIN 40  //sbelumnya led loop, fungsi menyala untuk tau stak
#define LED_NET_PIN 41  //sebeumnya led wifi , menyala saaat terhubug wifi
#define LED_DAT_PIN 42  //sebelumnya led run, fungsinya untuk menyala saat pemuaran audio

#define TFT_MISO 12
#define TFT_MOSI 13
#define TFT_SCK 11
#define TFT_DC 14
#define TFT_RST 21
#define TFT_CS 47
#define TFT_LED 10

#define BTN_BACK_PIN 7
#define BTN_DOWN_PIN 15
#define BTN_UP_PIN 16
#define BTN_OK_PIN 17

#define I2S_DIN_PIN 4
#define I2S_BCLK_PIN 5
#define I2S_LRCLK_PIN 6

// belum digunakan tapi pin sudah di maping di layout pcb (touch)
#define T_CS 9
#define T_IRQ 3

// --- PIN DETEKSI HARDWARE ---
// HIGH = Non-Touchscreen (Tombol aktif)
// LOW  = Touchscreen (Tombol fisik dimatikan)
#define LCD_TYPE 18

/*
========================================================
PANDUAN PENAMAAN FILE AUDIO MP3 DI LITTLEFS
========================================================
Untuk sistem penyebutan nominal (Text-to-Speech manual), 
Anda WAJIB mengunggah file-file .mp3 berikut ke memori:

1.  Angka dasar: "1.mp3", "2.mp3", "3.mp3", ..., "9.mp3"
2.  Angka sepuluh: "10.mp3" (Suara: "Sepuluh")
3.  Angka sebelas: "11.mp3" (Suara: "Sebelas")
4.  Belasan: "belas.mp3" (Suara: "Belas")
5.  Puluhan: "puluh.mp3" (Suara: "Puluh")
6.  Seratus: "100.mp3" (Suara: "Seratus")
7.  Ratusan: "ratus.mp3" (Suara: "Ratus")
8.  Seribu: "1000.mp3" (Suara: "Seribu")
9.  Ribuan: "ribu.mp3" (Suara: "Ribu")
10. Jutaan: "juta.mp3" (Suara: "Juta")
11  Miliaran: "miliar.mp3" (Suara: "miliar")
12  Triliunan: "triliun.mp3" (Suara: "triliun")
13. Nada Notif Awal (Opsional): "notif.mp3" (Chime sebelum suara manusia)
14. Kata Pembuka: "sukses.mp3" (Suara: "Pembayaran berhasil")
15. Kata Penutup: "rupiah.mp3" (Suara: "Rupiah")
16. Notif Gagal (Opsional): "expired.mp3" (Suara: "Pembayaran gagal, waktu telah habis")

{"status": "berhasil", "nominal": 150000}

Contoh: Jika nominal 150.000, alat akan otomatis memutar:
sukses.mp3 -> 100.mp3 -> 5.mp3 -> puluh.mp3 -> ribu.mp3 -> rupiah.mp3
========================================================
*/

#endif