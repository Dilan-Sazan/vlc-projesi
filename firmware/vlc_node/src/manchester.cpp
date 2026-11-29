#include "manchester.h"

namespace vlc {

void ChipSync::reset() {
  locked_ = false;
  t2_ = 0;
  skew16_ = 0;
  lastHigh_ = 0;
  sum_ = 0;
  highSum_ = 0;
  count_ = 0;
}

int ChipSync::onPulse(uint8_t level, uint32_t dur) {
  if (!locked_) {
    if (level) {
      lastHigh_ = dur;
      return 0;
    }
    if (!lastHigh_) return 0;
    uint64_t period = (uint64_t)lastHigh_ + dur;  // = 4 Tc
    uint32_t high = lastHigh_;
    lastHigh_ = 0;
    int64_t diff = (int64_t)(period * count_) - (int64_t)sum_;
    if (diff < 0) diff = -diff;
    if (count_ && 8 * (uint64_t)diff <= sum_) {
      sum_ += period;
      highSum_ += high;
      if (++count_ >= kAcqPeriods) {
        t2_ = (uint32_t)(sum_ / (2 * (uint64_t)count_));
        skew16_ = (int32_t)(t2_ * 16) - (int32_t)((highSum_ * 16) / count_);
        locked_ = true;
      }
    } else {
      sum_ = period;
      highSum_ = high;
      count_ = 1;
    }
    return 0;
  }
  const int32_t skew = skew16_ / 16;
  int64_t d = (int64_t)dur + (level ? skew : -skew);  // asimetri telafisi
  if (d < 0) d = 0;
  const int64_t t2 = t2_;
  if (4 * d < t2) {
    reset();
    return -1;
  }
  int n;
  if (4 * d < 3 * t2) {
    n = 1;
  } else if (4 * d < 5 * t2) {
    n = 2;
  } else {
    reset();
    return -1;
  }
  // Asimetri izleme: yuksek darbe hala kisa (e < 0) ya da dusuk darbe hala uzunsa (e > 0) kestirim buyur
  int32_t e16 = (int32_t)(d * 16 - (int64_t)n * t2 * 8);
  skew16_ += (level ? -e16 : e16) / 16;
  if (n == 2) {
    int32_t delta = (int32_t)((d - t2) / (1 << kTrackShift));
    t2_ = (uint32_t)((int32_t)t2_ + delta);
  }
  return n;
}

int ManchesterBits::pushChip(uint8_t chip, bool allowSlip) {
  if (pending_ < 0) {
    pending_ = (int8_t)chip;
    return kNoBit;
  }
  uint8_t first = (uint8_t)pending_;
  pending_ = -1;
  if (first != chip) return first;
  if (allowSlip) {
    pending_ = (int8_t)chip;
    return kSlip;
  }
  return kViolation;
}

void SlotSync::reset() {
  locked_ = false;
  ts16_ = 0;
  skew16_ = 0;
  lastHigh_ = 0;
  sum_ = 0;
  highSum_ = 0;
  count_ = 0;
}

int SlotSync::onPulse(uint8_t level, uint32_t dur) {
  if (!locked_) {
    // Onsoz: OOK'ta 1 slot yuksek + 1 slot dusuk, PPM'de 1 + 3; periyot = yuksek + ardindan gelen dusuk
    if (level) {
      lastHigh_ = dur;
      return 0;
    }
    if (!lastHigh_) return 0;
    uint64_t period = (uint64_t)lastHigh_ + dur;
    uint32_t high = lastHigh_;
    lastHigh_ = 0;
    int64_t diff = (int64_t)(period * count_) - (int64_t)sum_;
    if (diff < 0) diff = -diff;
    if (count_ && 8 * (uint64_t)diff <= sum_) {  // %12,5: periyot asimetriden etkilenmez
      sum_ += period;
      highSum_ += high;
      if (++count_ >= kAcqPeriods) {
        ts16_ = (uint32_t)((sum_ * 16) / ((uint64_t)count_ * periodSlots_));
        // Onsozdeki yuksek darbeler tam 1 slot: olculen kisalma karsilastirici asimetrisidir
        skew16_ = (int32_t)ts16_ - (int32_t)((highSum_ * 16) / count_);
        locked_ = true;
      }
    } else {
      sum_ = period;
      highSum_ = high;
      count_ = 1;
    }
    return 0;
  }
  // Asimetri telafisi: yuksek darbeler skew kadar kisa, dusukler o kadar uzun gelir
  int64_t adj = (int64_t)dur * 16 + (level ? skew16_ : -skew16_);
  if (adj < 0) adj = 0;
  uint32_t n = (uint32_t)((adj + ts16_ / 2) / ts16_);
  if (n == 0 || n > kMaxRun) {
    reset();
    return -1;
  }
  int32_t est16 = (int32_t)(adj / n);
  ts16_ = (uint32_t)((int32_t)ts16_ + (est16 - (int32_t)ts16_) / 32);
  return (int)n;
}

int PpmSymbols::pushSlot(uint8_t s) {
  int out = kNoBit;
  if (s) {
    if (have_) return kViolation;  // bir sembolde iki isikli slot
    have_ = true;
    out = idx_;
  }
  if (++idx_ == 4) {
    bool ok = have_;
    idx_ = 0;
    have_ = false;
    if (!ok) return kViolation;  // isiksiz sembol
  }
  return out;
}

void VlcRx::setMod(Mod mod) {
  mod_ = mod;
  slot_.setPeriodSlots(mod == MOD_PPM4 ? 4 : 2);
  reset();
}

void VlcRx::reset() {
  sync_.reset();
  slot_.reset();
  resetChain();
}

RxResult VlcRx::pushBit(uint8_t bit) { return frame_.pushBit(bit); }

RxResult VlcRx::onPulse(uint8_t level, uint32_t durUs) {
  if (mod_ != MOD_MANCHESTER) {
    bool wasLocked = slot_.locked();
    int n = slot_.onPulse(level, durUs);
    if (n < 0) {
      if (!frame_.hunting()) syncLosses++;
      resetChain();
      return RX_NONE;
    }
    if (!wasLocked) {
      // Kilit onsozdeki bir dusuk darbenin sonunda olusur. PPM onsozu "10" sembolleri: isik 2. slotta,
      // ardindan 3 karanlik slot (3, 0, 1) -> siradaki darbe yeni sembolun 2. slotu.
      if (slot_.locked()) ppm_.reset(2);
      return RX_NONE;
    }
    RxResult result = RX_NONE;
    for (int i = 0; i < n; i++) {
      if (mod_ == MOD_OOK) {
        RxResult r = pushBit(level);
        if (r != RX_NONE) result = r;
        continue;
      }
      int v = ppm_.pushSlot(level);
      if (v == PpmSymbols::kViolation) {
        violations++;
        slot_.reset();  // sembol hizasi kaybolmus olabilir: yeniden kilitlen
        resetChain();
        return result;
      }
      if (v < 0) continue;
      RxResult r1 = pushBit((uint8_t)(v >> 1));
      RxResult r2 = pushBit((uint8_t)(v & 1));
      if (r1 != RX_NONE) result = r1;
      if (r2 != RX_NONE) result = r2;
    }
    return result;
  }

  int n = sync_.onPulse(level, durUs);
  if (n < 0) {
    if (!frame_.hunting()) syncLosses++;
    resetChain();
    return RX_NONE;
  }
  RxResult result = RX_NONE;
  for (int i = 0; i < n; i++) {
    int bit = bits_.pushChip(level, frame_.hunting());
    if (bit == ManchesterBits::kViolation) {
      violations++;
      resetChain();
      continue;
    }
    if (bit < 0) continue;
    RxResult r = frame_.pushBit((uint8_t)bit);
    if (r != RX_NONE) result = r;
  }
  return result;
}

}  // namespace vlc
