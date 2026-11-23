#include "hamming74.h"

namespace vlc {

const uint8_t kHammingEnc[16] = {0x00, 0x69, 0x2A, 0x43, 0x4C, 0x25, 0x66, 0x0F,
                                 0x70, 0x19, 0x5A, 0x33, 0x3C, 0x55, 0x16, 0x7F};

uint8_t hammingDecode(uint8_t cw, bool* corrected) {
  cw &= 0x7F;
  // c(k) = konum k'daki bit (k = 1..7, konum 1 en anlamli)
  auto c = [&](int k) -> uint8_t { return (cw >> (7 - k)) & 1; };
  uint8_t s1 = c(1) ^ c(3) ^ c(5) ^ c(7);
  uint8_t s2 = c(2) ^ c(3) ^ c(6) ^ c(7);
  uint8_t s3 = c(4) ^ c(5) ^ c(6) ^ c(7);
  uint8_t syn = (uint8_t)((s3 << 2) | (s2 << 1) | s1);
  *corrected = syn != 0;
  if (syn) cw ^= (uint8_t)(1 << (7 - syn));
  return (uint8_t)((((cw >> 4) & 1) << 3) | (((cw >> 2) & 1) << 2) | (((cw >> 1) & 1) << 1) | (cw & 1));
}

}  // namespace vlc
