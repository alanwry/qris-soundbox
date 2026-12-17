#ifndef QRCODE_GEN_H
#define QRCODE_GEN_H

#include <stdint.h>

#define QRCODE_MAX_VERSION 20
#define QRCODE_MAX_SIZE (QRCODE_MAX_VERSION * 4 + 17)
#define QRCODE_BUF_BYTES ((QRCODE_MAX_SIZE * QRCODE_MAX_SIZE + 7) / 8)

// Generate QR Code (Byte mode, ECC Level L, Version 1..20) dari string teks.
// Mengembalikan ukuran sisi QR (misal 21..97), atau 0 jika gagal/terlalu panjang.
int qrcode_generate(const char* text, uint8_t* out_modules, int max_buf_bytes);

// Baca apakah modul (x, y) bernilai hitam (true) atau putih (false).
bool qrcode_get_module(const uint8_t* modules, int size, int x, int y);

#endif
