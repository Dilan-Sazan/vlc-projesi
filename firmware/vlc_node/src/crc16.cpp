#include "crc16.h"

namespace vlc {

namespace {

uint16_t table[256];
bool tableReady = false;

void buildTable() {
  for (int i = 0; i < 256; i++) {
    uint16_t c = (uint16_t)(i << 8);
    for (int k = 0; k < 8; k++) {
      c = (c & 0x8000) ? (uint16_t)((c << 1) ^ 0x1021) : (uint16_t)(c << 1);
    }
    table[i] = c;
  }
  tableReady = true;
}

}  // namespace

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc) {
  if (!tableReady) buildTable();
  for (size_t i = 0; i < len; i++) {
    crc = (uint16_t)((crc << 8) ^ table[((crc >> 8) ^ data[i]) & 0xFF]);
  }
  return crc;
}

}  // namespace vlc
