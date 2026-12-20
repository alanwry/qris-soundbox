#include "audio_control.h"
#include "config.h"
#include "led_control.h"  // Memasukkan kontrol LED RUN
#include "buzzer_control.h"
#include <LittleFS.h>
#include <vector>
#include <Preferences.h>  // Tambahan untuk membaca memori volume
#include "AudioGeneratorMP3.h"
#include "AudioOutputI2S.h"
#include "AudioFileSourceLittleFS.h"

// Objek Library Audio
AudioGeneratorMP3 *mp3;
AudioFileSourceLittleFS *file = nullptr;
AudioOutputI2S *out;

// Antrean Playlist & Pengaman (Mutex) FreeRTOS
std::vector<String> playlist;
SemaphoreHandle_t audioMutex;

// Penanda status audio (agar tidak spam digitalWrite)
volatile bool is_audio_playing = false;

void init_audio() {
  audioMutex = xSemaphoreCreateMutex();

  out = new AudioOutputI2S();
  out->SetPinout(I2S_BCLK_PIN, I2S_LRCLK_PIN, I2S_DIN_PIN);

  // --- BACA VOLUME DARI PREFERENCES ---
  Preferences prefs;
  prefs.begin("settings", true);                   // true = Read Only
  int saved_volume = prefs.getInt("volume", 100);  // Default 100 jika belum ada
  prefs.end();

  // Konversi 0-100 menjadi 0.0 - 1.0
  float gain = (float)saved_volume / 100.0;
  out->SetGain(gain);

  mp3 = new AudioGeneratorMP3();
  Serial.printf("[AUDIO] I2S MAX98357A Siap. Volume awal: %d%%\n", saved_volume);
}

// --- FUNGSI BARU: SETTING VOLUME DARI LCD ---
void set_audio_volume(int volume) {
  if (out != nullptr) {
    // Pastikan rentang aman 0-100
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;

    float gain = (float)volume / 100.0;
    out->SetGain(gain);
    Serial.printf("[AUDIO] Volume diubah ke: %d%%\n", volume);
  }
}

// Tambahkan file ke antrean (Aman untuk Multi-Tasking)
void enqueue_audio(String filename) {
  xSemaphoreTake(audioMutex, portMAX_DELAY);
  playlist.push_back("/" + filename);
  xSemaphoreGive(audioMutex);
}

// --- ALGORITMA PENYEBUTAN NOMINAL (Terbilang hingga Triliun) ---
void generate_terbilang(uint64_t angka) {
  if (angka == 0) return;

  if (angka < 10) {
    enqueue_audio(String((uint32_t)angka) + ".mp3");  // Dikonversi kecil untuk nama file
  } else if (angka == 10) {
    enqueue_audio("10.mp3");
  } else if (angka == 11) {
    enqueue_audio("11.mp3");
  } else if (angka < 20) {
    enqueue_audio(String((uint32_t)(angka - 10)) + ".mp3");
    enqueue_audio("belas.mp3");
  } else if (angka < 100) {
    enqueue_audio(String((uint32_t)(angka / 10)) + ".mp3");
    enqueue_audio("puluh.mp3");
    generate_terbilang(angka % 10);
  } else if (angka < 200) {
    enqueue_audio("100.mp3");
    generate_terbilang(angka % 100);
  } else if (angka < 1000) {
    enqueue_audio(String((uint32_t)(angka / 100)) + ".mp3");
    enqueue_audio("ratus.mp3");
    generate_terbilang(angka % 100);
  } else if (angka < 2000) {
    enqueue_audio("1000.mp3");
    generate_terbilang(angka % 1000);
  } else if (angka < 1000000) {
    generate_terbilang(angka / 1000);
    enqueue_audio("ribu.mp3");
    generate_terbilang(angka % 1000);
  } else if (angka < 1000000000ULL) {  // Jutaan
    generate_terbilang(angka / 1000000ULL);
    enqueue_audio("juta.mp3");
    generate_terbilang(angka % 1000000ULL);
  } else if (angka < 1000000000000ULL) {  // Miliaran
    generate_terbilang(angka / 1000000000ULL);
    enqueue_audio("miliar.mp3");
    generate_terbilang(angka % 1000000000ULL);
  } else {  // Triliunan (Hingga ratusan triliun)
    generate_terbilang(angka / 1000000000000ULL);
    enqueue_audio("triliun.mp3");
    generate_terbilang(angka % 1000000000000ULL);
  }
}

// Fungsi utama (Parameter diubah ke uint64_t)
void play_payment_success(uint64_t nominal) {
  // Putar suara notif chime terlebih dahulu sebelum suara manusia
  if (LittleFS.exists("/notif.mp3")) {
    enqueue_audio("notif.mp3");
  } else {
    play_upload_sound();
  }

  enqueue_audio("sukses.mp3");
  generate_terbilang(nominal);
  enqueue_audio("rupiah.mp3");

  Serial.print("[AUDIO] Menambahkan antrean suara untuk nominal: ");
  Serial.println((unsigned long long)nominal);
}

void play_payment_failed() {
  if (LittleFS.exists("/expired.mp3")) {
    enqueue_audio("expired.mp3");
  } else {
    play_keybeep_sound();
  }
  Serial.println("[AUDIO] Notifikasi pembayaran gagal/kedaluwarsa dipicu.");
}

bool is_audio_active() {
  if (audioMutex == NULL) return false;
  xSemaphoreTake(audioMutex, portMAX_DELAY);
  bool active = is_audio_playing || !playlist.empty();
  xSemaphoreGive(audioMutex);
  return active;
}

// Engine Audio (Harus berjalan tanpa henti di Task khusus)
void audio_loop() {
  // Jika sedang memutar, jalankan mesin dekoder
  if (mp3->isRunning()) {
    if (!mp3->loop()) {
      // Jika file habis, segera hentikan dan bersihkan memori
      mp3->stop();
      if (file != nullptr) {
        delete file;
        file = nullptr;
      }
    } else {
      return;  // Masih asyik memutar, biarkan berlanjut.
    }
  }

  // --- BLOK EKSEKUSI FILE BERIKUTNYA ---
  xSemaphoreTake(audioMutex, portMAX_DELAY);
  if (!playlist.empty()) {
    String next_file = playlist.front();
    playlist.erase(playlist.begin());
    xSemaphoreGive(audioMutex);

    if (LittleFS.exists(next_file)) {
      File checkFile = LittleFS.open(next_file, "r");
      size_t fileSize = checkFile.size();
      checkFile.close();

      if (fileSize > 100) {
        Serial.println("[AUDIO] Sedang memutar: " + next_file);

        if (!is_audio_playing) {
          is_audio_playing = true;
          set_audio_playing_led(true);
        }

        // Buka dan Mainkan file dengan kilat!
        file = new AudioFileSourceLittleFS(next_file.c_str());
        mp3->begin(file, out);
      }
    }
  } else {
    xSemaphoreGive(audioMutex);
    if (is_audio_playing) {
      is_audio_playing = false;
      set_audio_playing_led(false);
    }
  }
}