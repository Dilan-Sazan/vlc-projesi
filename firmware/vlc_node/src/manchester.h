// Manchester kodlama ve darbe surelerinden cerceve alma (host/vlc/manchester.py ile ayni).
//
// Gosterim: 1 = yuksekten dusuge (cipler 1,0), 0 = dusukten yuksege (0,1).
// Verici, cercevenin sonuna tek bir '1' durdurma cipi ekler, sonra hat bosta '0' kalir.
//
// Alici zinciri:
//   darbe (seviye, sure_us) -> ChipSync -> cipler -> ManchesterBits -> bitler -> FrameReceiver
//
// Ayni cerceve bitleri iki baska modulasyonla da gonderilebilir (T4 deneyi); "slot" = bir cip suresi:
//   NRZ-OOK : her bit bir slot (1 = isik). Sona tek bir '1' durdurma slotu eklenir. Bit hizi = slot hizi.
//   4-PPM   : her 2 bit (b1 b0) bir sembol = 4 slot, isik yalniz v = 2*b1 + b0 numarali slotta yanar.
//             Bit hizi = slot hizi / 2 (Manchester ile ayni). Durdurma slotu gerekmez.
// Bu ikisinde alici, onsozdeki yukselen kenarlar arasi sureden (OOK: 2, PPM: 4 slot) slot suresini
// kestirir (SlotSync); boylece karsilastiricinin yuksek/dusuk darbe asimetrisi kestirimi bozmaz.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "frame.h"

namespace vlc {

enum Mod : uint8_t { MOD_MANCHESTER = 0, MOD_OOK = 1, MOD_PPM4 = 2 };

// nbits bitlik cerceve icin toplam cip sayisi (durdurma cipi dahil)
inline size_t chipCount(size_t nbits) { return 2 * nbits + 1; }

// i. cip (0 <= i < chipCount(nbits))
inline uint8_t chipAt(const uint8_t* bits, size_t nbits, size_t i) {
  if (i >= 2 * nbits) return 1;  // durdurma cipi
  return getBit(bits, i >> 1) ^ (uint8_t)(i & 1);
}

// Modulasyona gore toplam slot sayisi ve i. slot (verici ve yazilimsal geri dongu kullanir)
inline size_t slotCount(Mod m, size_t nbits) {
  if (m == MOD_OOK) return nbits + 1;
  if (m == MOD_PPM4) return 4 * ((nbits + 1) / 2);  // 2 bit = 4 slot
  return chipCount(nbits);
}

inline uint8_t slotAt(Mod m, const uint8_t* bits, size_t nbits, size_t i) {
  if (m == MOD_OOK) return i < nbits ? getBit(bits, i) : 1;
  if (m == MOD_PPM4) {
    size_t j = 2 * (i >> 2);
    uint8_t v = (uint8_t)((getBit(bits, j) << 1) | (j + 1 < nbits ? getBit(bits, j + 1) : 0));
    return (uint8_t)((i & 3) == v);
  }
  return chipAt(bits, nbits, i);
}

// OOK/PPM: onsozdeki yukselen kenarlar arasi periyottan slot suresini kestirir, darbeleri slot sayisina cevirir.
class SlotSync {
 public:
  static constexpr uint32_t kAcqPeriods = 5;  // kilit icin ardisik tutarli periyot
  static constexpr uint32_t kMaxRun = 48;     // daha uzun duz bolge = bosta hat / senkron kaybi

  SlotSync() { reset(); }
  void reset();
  void setPeriodSlots(uint8_t p) { periodSlots_ = p; reset(); }
  // Donus: slot sayisi (>=1), kilitlenmeden once 0, senkron kaybinda -1
  int onPulse(uint8_t level, uint32_t durUs);
  bool locked() const { return locked_; }
  uint32_t slotUs() const { return (uint32_t)(ts16_ >> 4); }
  int32_t skewUs() const { return skew16_ / 16; }

 private:
  bool locked_;
  uint8_t periodSlots_ = 2;
  uint32_t ts16_;      // slot suresi * 16 (us)
  int32_t skew16_;     // yuksek darbelerin kisalmasi * 16 (us), onsozden olculur
  uint32_t lastHigh_;  // son yuksek darbe (periyot = yuksek + ardindan gelen dusuk)
  uint64_t sum_, highSum_;
  uint32_t count_;
};

// 4-PPM sembol cozucu: slot akisini 2'ser bite cevirir
class PpmSymbols {
 public:
  static constexpr int kNoBit = -1, kViolation = -3;
  PpmSymbols() { reset(); }
  void reset(uint8_t phase = 0) {
    idx_ = phase;
    have_ = false;
  }
  // Donus: 0..3 sembol degeri (isikli slot gorulunce hemen), kNoBit veya kViolation
  int pushSlot(uint8_t s);

 private:
  uint8_t idx_;
  bool have_;
};

// Onsozden cip suresini ve darbe asimetrisini kestirir; darbeleri 1 veya 2 cipe cevirir.
// 0xAA onsozu Manchester'da 2 cip yuksek + 2 cip dusuk darbeler uretir. Periyot (yuksek + ardindan gelen
// dusuk = 4 Tc) karsilastiricinin asimetrisinden etkilenmez; yuksek darbelerin 2 Tc'den kisaligi asimetridir.
// Kilitten sonra her darbenin karar hatasiyla asimetri kestirimi surekli guncellenir (1/16 adim):
// boylece onsozdeki az sayidaki olcumun gurultusu cerceve boyunca sonumlenir.
class ChipSync {
 public:
  static constexpr uint32_t kAcqPeriods = 4;  // kilit icin ardisik tutarli periyot (8 darbe)
  static constexpr int kTrackShift = 4;       // t2 += (sure - t2) / 16

  ChipSync() { reset(); }
  void reset();
  // Donus: cip sayisi (0, 1, 2) veya senkron kaybinda -1
  int onPulse(uint8_t level, uint32_t durUs);
  bool locked() const { return locked_; }
  uint32_t chipUs() const { return t2_ / 2; }
  int32_t skewUs() const { return skew16_ / 16; }

 private:
  bool locked_;
  uint32_t t2_;     // 2*Tc kestirimi (us)
  int32_t skew16_;  // yuksek darbelerin kisalmasi * 16 (us)
  uint32_t lastHigh_;
  uint64_t sum_, highSum_;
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
  explicit VlcRx(bool fec = false, Mod mod = MOD_MANCHESTER) : frame_(fec) { setMod(mod); }
  void setFec(bool fec) { reset(); frame_.setFec(fec); }
  void setMod(Mod mod);
  Mod mod() const { return mod_; }
  void reset();
  RxResult onPulse(uint8_t level, uint32_t durUs);

  const FrameReceiver& frame() const { return frame_; }
  const ChipSync& sync() const { return sync_; }
  // Kestirilen cip/slot suresi (us)
  uint32_t chipUs() const { return mod_ == MOD_MANCHESTER ? sync_.chipUs() : slot_.slotUs(); }
  uint32_t syncLosses = 0;
  uint32_t violations = 0;

 private:
  void resetChain() {
    bits_.reset();
    ppm_.reset();
    frame_.reset();
  }
  RxResult pushBit(uint8_t bit);
  Mod mod_ = MOD_MANCHESTER;
  ChipSync sync_;
  SlotSync slot_;
  PpmSymbols ppm_;
  ManchesterBits bits_;
  FrameReceiver frame_;
};

}  // namespace vlc
