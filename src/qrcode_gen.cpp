#include "qrcode_gen.h"
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace {

// Tabel ISO/IEC 18004 ECC Level L untuk Versi 1..20
const uint8_t ECC_CODEWORDS_PER_BLOCK_L[21] = {
  0,
  7, 10, 15, 20, 26, 18, 20, 24, 30, 18,
  20, 24, 26, 30, 22, 24, 28, 30, 28, 28
};

const uint8_t NUM_ERROR_CORRECTION_BLOCKS_L[21] = {
  0,
  1, 1, 1, 1, 1, 2, 2, 2, 2, 4,
  4, 4, 4, 4, 6, 6, 6, 6, 7, 8
};

const uint16_t DATA_CAPACITY_BYTES_L[21] = {
  0,
  17, 32, 53, 78, 106, 134, 154, 192, 230, 271,
  321, 367, 425, 458, 520, 586, 644, 718, 792, 858
};

inline bool get_bit_buf(const uint8_t* buf, int size, int x, int y) {
  int idx = y * size + x;
  return (buf[idx >> 3] >> (idx & 7)) & 1;
}

inline void set_bit_buf(uint8_t* buf, int size, int x, int y, bool val) {
  int idx = y * size + x;
  if (val) buf[idx >> 3] |= (1U << (idx & 7));
  else buf[idx >> 3] &= ~(1U << (idx & 7));
}

uint8_t gf_mul(uint8_t x, uint8_t y) {
  uint8_t z = 0;
  for (int i = 7; i >= 0; i--) {
    z = (uint8_t)((z << 1) ^ ((z >> 7) * 0x11D));
    if ((y >> i) & 1) z ^= x;
  }
  return z;
}

void rs_compute_divisor(int degree, uint8_t* result) {
  memset(result, 0, degree);
  result[degree - 1] = 1;
  uint8_t root = 1;
  for (int i = 0; i < degree; i++) {
    for (int j = 0; j < degree; j++) {
      result[j] = gf_mul(result[j], root);
      if (j + 1 < degree) result[j] ^= result[j + 1];
    }
    root = gf_mul(root, 0x02);
  }
}

void rs_compute_remainder(const uint8_t* data, int dataLen, const uint8_t* divisor, int degree, uint8_t* result) {
  memset(result, 0, degree);
  for (int i = 0; i < dataLen; i++) {
    uint8_t factor = data[i] ^ result[0];
    memmove(result, result + 1, degree - 1);
    result[degree - 1] = 0;
    for (int j = 0; j < degree; j++) {
      result[j] ^= gf_mul(divisor[j], factor);
    }
  }
}

int get_alignment_positions(int version, int* out_pos) {
  if (version == 1) return 0;
  int numAlign = version / 7 + 2;
  int step = (version * 4 + numAlign * 2 + 1) / (numAlign * 2 - 2) * 2;
  out_pos[0] = 6;
  int pos = version * 4 + 10;
  for (int i = numAlign - 1; i >= 1; i--) {
    out_pos[i] = pos;
    pos -= step;
  }
  return numAlign;
}

void set_func_module(uint8_t* modules, uint8_t* isFunc, int size, int x, int y, bool isDark) {
  set_bit_buf(modules, size, x, y, isDark);
  set_bit_buf(isFunc, size, x, y, true);
}

void draw_finder_pattern(uint8_t* modules, uint8_t* isFunc, int size, int cx, int cy) {
  for (int dy = -4; dy <= 4; dy++) {
    for (int dx = -4; dx <= 4; dx++) {
      int xx = cx + dx;
      int yy = cy + dy;
      if (xx >= 0 && xx < size && yy >= 0 && yy < size) {
        int dist = (dx < 0 ? -dx : dx);
        int dyAbs = (dy < 0 ? -dy : dy);
        if (dyAbs > dist) dist = dyAbs;
        set_func_module(modules, isFunc, size, xx, yy, dist != 2 && dist != 4);
      }
    }
  }
}

void draw_alignment_pattern(uint8_t* modules, uint8_t* isFunc, int size, int cx, int cy) {
  for (int dy = -2; dy <= 2; dy++) {
    for (int dx = -2; dx <= 2; dx++) {
      int dist = (dx < 0 ? -dx : dx);
      int dyAbs = (dy < 0 ? -dy : dy);
      if (dyAbs > dist) dist = dyAbs;
      set_func_module(modules, isFunc, size, cx + dx, cy + dy, dist != 1);
    }
  }
}

void draw_format_bits(uint8_t* modules, uint8_t* isFunc, int size, int mask) {
  // ECC Level L = 01
  uint32_t data = (1U << 3) | (uint32_t)mask;
  uint32_t rem = data;
  for (int i = 0; i < 10; i++) {
    rem = (rem << 1) ^ ((rem >> 9) * 0x537U);
  }
  uint32_t bits = ((data << 10) | rem) ^ 0x5412U;

  for (int i = 0; i <= 5; i++) set_func_module(modules, isFunc, size, 8, i, (bits >> i) & 1);
  set_func_module(modules, isFunc, size, 8, 7, (bits >> 6) & 1);
  set_func_module(modules, isFunc, size, 8, 8, (bits >> 7) & 1);
  set_func_module(modules, isFunc, size, 7, 8, (bits >> 8) & 1);
  for (int i = 9; i < 15; i++) set_func_module(modules, isFunc, size, 14 - i, 8, (bits >> i) & 1);

  for (int i = 0; i < 8; i++) set_func_module(modules, isFunc, size, size - 1 - i, 8, (bits >> i) & 1);
  for (int i = 8; i < 15; i++) set_func_module(modules, isFunc, size, 8, size - 15 + i, (bits >> i) & 1);
  set_func_module(modules, isFunc, size, 8, size - 8, true);
}

void draw_version_bits(uint8_t* modules, uint8_t* isFunc, int size, int version) {
  if (version < 7) return;
  uint32_t rem = (uint32_t)version;
  for (int i = 0; i < 12; i++) {
    rem = (rem << 1) ^ ((rem >> 11) * 0x1F25U);
  }
  uint32_t bits = ((uint32_t)version << 12) | rem;

  for (int i = 0; i < 18; i++) {
    bool bit = (bits >> i) & 1;
    int a = size - 11 + (i % 3);
    int b = i / 3;
    set_func_module(modules, isFunc, size, a, b, bit);
    set_func_module(modules, isFunc, size, b, a, bit);
  }
}

void apply_mask(uint8_t* modules, const uint8_t* isFunc, int size, int mask) {
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      if (get_bit_buf(isFunc, size, x, y)) continue;
      bool invert = false;
      switch (mask) {
        case 0: invert = ((x + y) % 2) == 0; break;
        case 1: invert = (y % 2) == 0; break;
        case 2: invert = (x % 3) == 0; break;
        case 3: invert = ((x + y) % 3) == 0; break;
        case 4: invert = ((x / 3 + y / 2) % 2) == 0; break;
        case 5: invert = ((x * y) % 2 + (x * y) % 3) == 0; break;
        case 6: invert = (((x * y) % 2 + (x * y) % 3) % 2) == 0; break;
        case 7: invert = (((x + y) % 2 + (x * y) % 3) % 2) == 0; break;
      }
      if (invert) {
        set_bit_buf(modules, size, x, y, !get_bit_buf(modules, size, x, y));
      }
    }
  }
}

int finder_penalty_count_patterns(const int* runHistory) {
  int n = runHistory[1];
  bool core = n > 0 && runHistory[2] == n && runHistory[3] == n * 3 &&
              runHistory[4] == n && runHistory[5] == n;
  return (core && runHistory[0] >= n * 4 && runHistory[6] >= n ? 1 : 0) +
         (core && runHistory[6] >= n * 4 && runHistory[0] >= n ? 1 : 0);
}

void finder_penalty_add_history(int currentRunLength, int* runHistory, int size) {
  if (runHistory[0] == 0) currentRunLength += size;
  memmove(runHistory + 1, runHistory, 6 * sizeof(int));
  runHistory[0] = currentRunLength;
}

int finder_penalty_terminate_and_count(bool currentRunColor, int currentRunLength, int* runHistory, int size) {
  if (currentRunColor) {
    finder_penalty_add_history(currentRunLength, runHistory, size);
    currentRunLength = 0;
  }
  currentRunLength += size;
  finder_penalty_add_history(currentRunLength, runHistory, size);
  return finder_penalty_count_patterns(runHistory);
}

long get_penalty_score(const uint8_t* modules, int size) {
  long result = 0;

  // N1 & N3: baris
  for (int y = 0; y < size; y++) {
    bool runColor = false;
    int runX = 0;
    int runHistory[7] = {0};
    for (int x = 0; x < size; x++) {
      bool c = get_bit_buf(modules, size, x, y);
      if (c == runColor) {
        runX++;
        if (runX == 5) result += 3;
        else if (runX > 5) result += 1;
      } else {
        finder_penalty_add_history(runX, runHistory, size);
        if (!runColor) result += finder_penalty_count_patterns(runHistory) * 40;
        runColor = c;
        runX = 1;
      }
    }
    result += finder_penalty_terminate_and_count(runColor, runX, runHistory, size) * 40;
  }

  // N1 & N3: kolom
  for (int x = 0; x < size; x++) {
    bool runColor = false;
    int runY = 0;
    int runHistory[7] = {0};
    for (int y = 0; y < size; y++) {
      bool c = get_bit_buf(modules, size, x, y);
      if (c == runColor) {
        runY++;
        if (runY == 5) result += 3;
        else if (runY > 5) result += 1;
      } else {
        finder_penalty_add_history(runY, runHistory, size);
        if (!runColor) result += finder_penalty_count_patterns(runHistory) * 40;
        runColor = c;
        runY = 1;
      }
    }
    result += finder_penalty_terminate_and_count(runColor, runY, runHistory, size) * 40;
  }

  // N2: blok 2x2
  for (int y = 0; y < size - 1; y++) {
    for (int x = 0; x < size - 1; x++) {
      bool c = get_bit_buf(modules, size, x, y);
      if (c == get_bit_buf(modules, size, x + 1, y) &&
          c == get_bit_buf(modules, size, x, y + 1) &&
          c == get_bit_buf(modules, size, x + 1, y + 1)) {
        result += 3;
      }
    }
  }

  // N4: rasio hitam
  int dark = 0;
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      if (get_bit_buf(modules, size, x, y)) dark++;
    }
  }
  int total = size * size;
  int k = (int)((labs((long)dark * 20L - (long)total * 10L) + total - 1) / total) - 1;
  if (k > 0) result += k * 10L;

  return result;
}

class BitStream {
public:
  std::vector<uint8_t> bytes;
  int bitLen = 0;

  void appendBits(uint32_t val, int numBits) {
    for (int i = numBits - 1; i >= 0; i--) {
      if ((bitLen & 7) == 0) bytes.push_back(0);
      if ((val >> i) & 1) {
        bytes[bitLen >> 3] |= (1U << (7 - (bitLen & 7)));
      }
      bitLen++;
    }
  }
};

} // namespace

int qrcode_generate(const char* text, uint8_t* out_modules, int max_buf_bytes) {
  if (!text || !out_modules) return 0;
  int textLen = (int)strlen(text);
  if (textLen == 0) return 0;

  int version = 0;
  for (int v = 1; v <= QRCODE_MAX_VERSION; v++) {
    if (textLen <= (int)DATA_CAPACITY_BYTES_L[v]) {
      version = v;
      break;
    }
  }
  if (version == 0) return 0;

  int size = version * 4 + 17;
  int bufBytes = (size * size + 7) / 8;
  if (max_buf_bytes < bufBytes) return 0;

  memset(out_modules, 0, bufBytes);
  std::vector<uint8_t> isFunc(bufBytes, 0);

  // 1. Gambar pola fungsi (Timing, Finder, Alignment, Format placeholder, Version)
  for (int i = 0; i < size; i++) {
    set_func_module(out_modules, isFunc.data(), size, 6, i, (i % 2) == 0);
    set_func_module(out_modules, isFunc.data(), size, i, 6, (i % 2) == 0);
  }
  draw_finder_pattern(out_modules, isFunc.data(), size, 3, 3);
  draw_finder_pattern(out_modules, isFunc.data(), size, size - 4, 3);
  draw_finder_pattern(out_modules, isFunc.data(), size, 3, size - 4);

  int alignPos[7];
  int numAlign = get_alignment_positions(version, alignPos);
  for (int i = 0; i < numAlign; i++) {
    for (int j = 0; j < numAlign; j++) {
      if ((i == 0 && j == 0) || (i == 0 && j == numAlign - 1) || (i == numAlign - 1 && j == 0)) continue;
      draw_alignment_pattern(out_modules, isFunc.data(), size, alignPos[i], alignPos[j]);
    }
  }

  draw_format_bits(out_modules, isFunc.data(), size, 0);
  draw_version_bits(out_modules, isFunc.data(), size, version);

  // Hitung modul data tersedia
  int totalDataModules = 0;
  for (int y = 0; y < size; y++) {
    for (int x = 0; x < size; x++) {
      if (!get_bit_buf(isFunc.data(), size, x, y)) totalDataModules++;
    }
  }

  int rawCodewords = totalDataModules / 8;
  int numBlocks = NUM_ERROR_CORRECTION_BLOCKS_L[version];
  int blockEccLen = ECC_CODEWORDS_PER_BLOCK_L[version];
  int totalDataCodewords = rawCodewords - blockEccLen * numBlocks;

  // 2. Encode data Byte mode (0100) + panjang + isi + terminator + padding
  BitStream bs;
  bs.bytes.reserve(totalDataCodewords);
  bs.appendBits(0x4, 4); // Byte mode
  bs.appendBits((uint32_t)textLen, (version <= 9) ? 8 : 16);
  for (int i = 0; i < textLen; i++) {
    bs.appendBits((uint8_t)text[i], 8);
  }
  int dataCapBits = totalDataCodewords * 8;
  int termLen = dataCapBits - bs.bitLen;
  if (termLen > 4) termLen = 4;
  if (termLen > 0) bs.appendBits(0, termLen);
  if ((bs.bitLen & 7) != 0) bs.appendBits(0, 8 - (bs.bitLen & 7));

  uint8_t padByte = 0xEC;
  while ((int)bs.bytes.size() < totalDataCodewords) {
    bs.bytes.push_back(padByte);
    padByte ^= (0xEC ^ 0x11);
  }

  // 3. Hitung Reed-Solomon ECC & interleave seluruh blok
  int numShortBlocks = numBlocks - (rawCodewords % numBlocks);
  int shortBlockLen = rawCodewords / numBlocks;
  int shortDataLen = shortBlockLen - blockEccLen;

  uint8_t rsDiv[30];
  rs_compute_divisor(blockEccLen, rsDiv);

  std::vector<uint8_t> eccBuf(numBlocks * blockEccLen);
  std::vector<int> blockOffset(numBlocks);
  std::vector<int> blockDataLen(numBlocks);

  int pos = 0;
  for (int i = 0; i < numBlocks; i++) {
    int dLen = shortDataLen + (i >= numShortBlocks ? 1 : 0);
    blockOffset[i] = pos;
    blockDataLen[i] = dLen;
    rs_compute_remainder(bs.bytes.data() + pos, dLen, rsDiv, blockEccLen, eccBuf.data() + i * blockEccLen);
    pos += dLen;
  }

  std::vector<uint8_t> allCodewords;
  allCodewords.reserve(rawCodewords);
  int maxDataLen = shortDataLen + (numShortBlocks < numBlocks ? 1 : 0);
  for (int i = 0; i < maxDataLen; i++) {
    for (int b = 0; b < numBlocks; b++) {
      if (i < blockDataLen[b]) {
        allCodewords.push_back(bs.bytes[blockOffset[b] + i]);
      }
    }
  }
  for (int i = 0; i < blockEccLen; i++) {
    for (int b = 0; b < numBlocks; b++) {
      allCodewords.push_back(eccBuf[b * blockEccLen + i]);
    }
  }

  // 4. Tempatkan bit ke matriks secara zig-zag
  int bitIdx = 0;
  int totalBits = rawCodewords * 8;
  for (int right = size - 1; right >= 1; right -= 2) {
    if (right == 6) right = 5;
    for (int vert = 0; vert < size; vert++) {
      for (int j = 0; j < 2; j++) {
        int x = right - j;
        bool upward = ((right + 1) & 2) == 0;
        int y = upward ? (size - 1 - vert) : vert;
        if (!get_bit_buf(isFunc.data(), size, x, y) && bitIdx < totalBits) {
          bool bit = (allCodewords[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1;
          set_bit_buf(out_modules, size, x, y, bit);
          bitIdx++;
        }
      }
    }
  }

  // 5. Pilih mask dengan skor penalti terendah
  int bestMask = 0;
  long minPenalty = 0x7FFFFFFFL;
  for (int mask = 0; mask < 8; mask++) {
    apply_mask(out_modules, isFunc.data(), size, mask);
    draw_format_bits(out_modules, isFunc.data(), size, mask);
    long penalty = get_penalty_score(out_modules, size);
    if (penalty < minPenalty) {
      minPenalty = penalty;
      bestMask = mask;
    }
    apply_mask(out_modules, isFunc.data(), size, mask);
  }

  apply_mask(out_modules, isFunc.data(), size, bestMask);
  draw_format_bits(out_modules, isFunc.data(), size, bestMask);

  return size;
}

bool qrcode_get_module(const uint8_t* modules, int size, int x, int y) {
  if (!modules || x < 0 || y < 0 || x >= size || y >= size) return false;
  return get_bit_buf(modules, size, x, y);
}
