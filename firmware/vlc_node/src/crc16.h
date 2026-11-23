// CRC-16-CCITT: poli 0x1021, baslangic 0xFFFF, yansitma yok, cikis XOR yok.
// Kontrol degeri: crc16("123456789") == 0x29B1   (host/vlc/crc16.py ile ayni)
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vlc {

constexpr uint16_t kCrcInit = 0xFFFF;

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc = kCrcInit);

}  // namespace vlc
