// Manchester kodlama ve darbe surelerinden cerceve alma (host/vlc/manchester.py ile ayni).
//
// Gosterim: 1 = yuksekten dusuge (cipler 1,0), 0 = dusukten yuksege (0,1).
// Verici, cercevenin sonuna tek bir '1' durdurma cipi ekler, sonra hat bosta '0' kalir.
//
// Alici zinciri:
//   darbe (seviye, sure_us) -> ChipSync -> cipler -> ManchesterBits -> bitler -> FrameReceiver
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "frame.h"

namespace vlc {

// nbits bitlik cerceve icin toplam cip sayisi (durdurma cipi dahil)
inline size_t chipCount(size_t nbits) { return 2 * nbits + 1; }

// i. cip (0 <= i < chipCount(nbits))
inline uint8_t chipAt(const uint8_t* bits, size_t nbits, size_t i) {
  if (i >= 2 * nbits) return 1;  // durdurma cipi
  return getBit(bits, i >> 1) ^ (uint8_t)(i & 1);
}

// Onsozden cip suresini kestirir; darbeleri 1 veya 2 cipe cevirir.
class ChipSync {
 public:
  static constexpr uint32_t kAcqPulses = 8;  // kilit icin ardisik tutarli uzun darbe
  static constexpr int kTrackShift = 4;      // t2 += (sure - t2) / 16

  ChipSync() { reset(); }
  void reset();
  // Donus: cip sayisi (0, 1, 2) veya senkron kaybinda -1
  int onPulse(uint32_t durUs);
  bool locked() const { return locked_; }
  uint32_t chipUs() const { return t2_ / 2; }

 private:
  bool locked_;
  uint32_t t2_;  // 2*Tc kestirimi (us)
  uint64_t sum_;
  uint32_t count_;
};

class ManchesterBits {
 public:
  static constexpr int kNoBit = -1, kSlip = -2, kViolation = -3;
  ManchesterBits() { reset(); }
  void reset() { pending_ = -1; }
  // Donus: 0/1 bit, kNoBit, kSlip (avda faz kaydirma) veya kViolation (cerceve icinde 00/11)
  int pushChip(uint8_t chip, bool allowSlip);

 private:
  int8_t pending_;
};

class VlcRx {
 public:
  explicit VlcRx(bool fec = false) : frame_(fec) {}
  void setFec(bool fec) { reset(); frame_.setFec(fec); }
  void reset();
  RxResult onPulse(uint8_t level, uint32_t durUs);

  const FrameReceiver& frame() const { return frame_; }
  const ChipSync& sync() const { return sync_; }
  uint32_t syncLosses = 0;
  uint32_t violations = 0;

 private:
  void resetChain() { bits_.reset(); frame_.reset(); }
  ChipSync sync_;
  ManchesterBits bits_;
  FrameReceiver frame_;
};

}  // namespace vlc
