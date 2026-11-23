// Hamming(7,4). Kod sozcugu (MSB->LSB, konum 1..7): p1 p2 d1 p3 d2 d3 d4
// host/vlc/hamming74.py ile ayni.
#pragma once
#include <stdint.h>

namespace vlc {

extern const uint8_t kHammingEnc[16];

inline uint8_t hammingEncode(uint8_t nibble) { return kHammingEnc[nibble & 0x0F]; }

// 7 bitlik kod sozcugunu cozer; tek bit hatasi varsa duzeltir ve *corrected = true yapar.
uint8_t hammingDecode(uint8_t codeword, bool* corrected);

}  // namespace vlc
