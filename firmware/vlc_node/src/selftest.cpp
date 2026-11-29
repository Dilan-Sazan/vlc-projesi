#include "selftest.h"

#include <string.h>

#include "crc16.h"
#include "frame.h"
#include "hamming74.h"
#include "manchester.h"

namespace vlc {

namespace {

// Python: build_frame_bits(TYPE_DATA, 5, b"Merhaba VLC", fec)
const uint8_t kMsg[] = "Merhaba VLC";
const uint8_t kMsgLen = 11;
const size_t kVecBits = 152;
const uint8_t kVec[] = {0xAA, 0xAA, 0x7E, 0x01, 0x05, 0x0B, 0x4D, 0x65, 0x72, 0x68,
                        0x61, 0x62, 0x61, 0x20, 0x56, 0x4C, 0x43, 0x13, 0x96};
const size_t kVecFecBits = 248;
const uint8_t kVecFec[] = {0xAA, 0xAA, 0x7E, 0x01, 0xA4, 0x02, 0x50, 0x0C, 0xE6, 0x55, 0xCC,
                           0x94, 0x7A, 0xAC, 0xDC, 0x33, 0x69, 0xCC, 0xAB, 0x36, 0x95, 0x40,
                           0x12, 0xE6, 0x98, 0xF2, 0x64, 0x3D, 0x30, 0xCC, 0xE6};

int failures;

void check(Print& out, bool ok, const char* name) {
  out.print(ok ? "  [OK]   " : "  [HATA] ");
  out.println(name);
  if (!ok) failures++;
}

// Cerceve bitlerini slot/darbe dizisine cevirip alici zincirine besler (yazilimsal geri dongu).
// skewUs: karsilastirici asimetrisi benzetimi (yuksek darbeler bu kadar kisa, dusukler uzun).
RxResult loopback(VlcRx& rx, const uint8_t* bits, size_t nbits, uint32_t tcUs, int32_t skewUs = 0) {
  RxResult last = rx.onPulse(0, 50000);  // bosta hat
  Mod m = rx.mod();
  size_t nchips = slotCount(m, nbits);
  uint8_t level = slotAt(m, bits, nbits, 0);
  uint32_t run = 0;
  for (size_t i = 0; i <= nchips; i++) {
    uint8_t c = (i < nchips) ? slotAt(m, bits, nbits, i) : (uint8_t)!level;
    if (c == level) {
      run++;
      continue;
    }
    int32_t d = (int32_t)(run * tcUs) + (level ? -skewUs : skewUs);
    RxResult r = rx.onPulse(level, (uint32_t)d);
    if (r != RX_NONE) last = r;
    level = c;
    run = 1;
  }
  return last;
}

}  // namespace

int runSelfTest(Print& out) {
  failures = 0;
  out.println("== Oz-test ==");

  check(out, crc16((const uint8_t*)"123456789", 9) == 0x29B1, "CRC-16 kontrol degeri 0x29B1");

  bool hamOk = true;
  for (uint8_t n = 0; n < 16; n++) {
    bool fixed;
    if (hammingDecode(hammingEncode(n), &fixed) != n || fixed) hamOk = false;
    for (int b = 0; b < 7; b++) {
      if (hammingDecode(hammingEncode(n) ^ (1 << b), &fixed) != n || !fixed) hamOk = false;
    }
  }
  check(out, hamOk, "Hamming(7,4) tum tek bit hatalarini duzeltiyor");

  uint8_t bits[kMaxFrameBytes];
  size_t nb = buildFrameBits(kTypeData, 5, kMsg, kMsgLen, false, bits);
  check(out, nb == kVecBits && memcmp(bits, kVec, sizeof(kVec)) == 0, "Cerceve (FEC kapali) Python ile ayni");
  nb = buildFrameBits(kTypeData, 5, kMsg, kMsgLen, true, bits);
  check(out, nb == kVecFecBits && memcmp(bits, kVecFec, sizeof(kVecFec)) == 0, "Cerceve (Hamming) Python ile ayni");

  uint8_t payload[kMaxPayload];
  for (int i = 0; i < kMaxPayload; i++) payload[i] = (uint8_t)(i * 37 + 11);
  check(out, buildFrameBits(kTypeData, 0, payload, 64, false, bits) == 576, "64 B cerceve = 576 bit");
  check(out, buildFrameBits(kTypeData, 0, payload, 64, true, bits) == 990, "64 B Hamming cerceve = 990 bit");

  const uint32_t rates[] = {500, 100, 25};  // 2, 10, 40 kcip/s
  bool lbOk = true;
  for (uint32_t tc : rates) {
    for (int fec = 0; fec < 2; fec++) {
      VlcRx rx(fec);
      nb = buildFrameBits(kTypeData, 9, payload, 64, fec, bits);
      if (loopback(rx, bits, nb, tc) != RX_FRAME_OK || rx.frame().seq() != 9 ||
          memcmp(rx.frame().payload(), payload, 64) != 0) {
        lbOk = false;
      }
    }
  }
  check(out, lbOk, "Yazilimsal geri dongu (2/10/40 kcip/s, FEC kapali/acik)");

  bool modOk = true;
  for (Mod m : {MOD_OOK, MOD_PPM4, MOD_MANCHESTER}) {
    // Manchester alicisi asimetri telafisi yapmaz; OOK/PPM %35'e kadar dayanmali
    const int32_t skewPct = m == MOD_MANCHESTER ? 10 : 35;
    for (uint32_t tc : {500u, 100u, 50u}) {  // 2, 10, 20 kslot/s
      for (int fec = 0; fec < 2; fec++) {
        for (uint8_t seq : {0, 9, 200}) {  // 0: uzun sifir dizileri (seq ve tur alanlari)
          VlcRx rx(fec, m);
          nb = buildFrameBits(kTypeData, seq, payload, 64, fec, bits);
          RxResult r = loopback(rx, bits, nb, tc, (int32_t)tc * skewPct / 100);
          if (r != RX_FRAME_OK || rx.frame().seq() != seq || memcmp(rx.frame().payload(), payload, 64) != 0) {
            modOk = false;
            out.printf("    mod %d, Tc %u us, fec %d, seq %u (DATA): sonuc %d, senkron kaybi %u, ihlal %u\n", (int)m,
                       (unsigned)tc, fec, seq, (int)r, (unsigned)rx.syncLosses, (unsigned)rx.violations);
          }
          VlcRx rxa(fec, m);  // ACK cercevesi (bos yuk)
          nb = buildFrameBits(kTypeAck, seq, nullptr, 0, fec, bits);
          r = loopback(rxa, bits, nb, tc, (int32_t)tc * skewPct / 100);
          if (r != RX_FRAME_OK || rxa.frame().seq() != seq) {
            modOk = false;
            out.printf("    mod %d, Tc %u us, fec %d, seq %u (ACK): sonuc %d, senkron kaybi %u, ihlal %u\n", (int)m,
                       (unsigned)tc, fec, seq, (int)r, (unsigned)rxa.syncLosses, (unsigned)rxa.violations);
          }
        }
      }
    }
  }
  check(out, modOk, "OOK / 4-PPM (%35 darbe asimetrisi) ve Manchester (%10) geri dongu, DATA ve ACK");

  {
    VlcRx rx(false);
    nb = buildFrameBits(kTypeData, 1, payload, 16, false, bits);
    bits[7] ^= 0x01;  // yukte tek bit hatasi
    check(out, loopback(rx, bits, nb, 100) == RX_BAD_CRC, "Bit hatasi CRC ile reddediliyor");
  }
  {
    VlcRx rx(true);
    nb = buildFrameBits(kTypeData, 1, payload, 64, true, bits);
    size_t ncw = (nb - 24) / 7;
    for (size_t k = 0; k < ncw; k++) {
      size_t i = 24 + 7 * k + (k % 7);
      bits[i >> 3] ^= (uint8_t)(0x80 >> (i & 7));
    }
    bool ok = loopback(rx, bits, nb, 100) == RX_FRAME_OK && rx.frame().corrected() == ncw &&
              memcmp(rx.frame().payload(), payload, 64) == 0;
    check(out, ok, "Hamming her kod sozcugunde 1 hatayi duzeltiyor");
  }

  out.print(failures == 0 ? "Oz-test BASARILI" : "Oz-test BASARISIZ, hata sayisi: ");
  if (failures) out.print(failures);
  out.println();
  return failures;
}

}  // namespace vlc
