#include "manchester.h"

namespace vlc {

void ChipSync::reset() {
  locked_ = false;
  t2_ = 0;
  sum_ = 0;
  count_ = 0;
}

int ChipSync::onPulse(uint32_t dur) {
  const uint64_t d = dur;
  if (!locked_) {
    // |dur - ortalama| <= ortalama/4  <=>  4*|dur*count - sum| <= sum
    int64_t diff = (int64_t)(d * count_) - (int64_t)sum_;
    if (diff < 0) diff = -diff;
    if (count_ && 4 * (uint64_t)diff <= sum_) {
      sum_ += d;
      if (++count_ >= kAcqPulses) {
        t2_ = (uint32_t)(sum_ / count_);
        locked_ = true;
      }
    } else {
      sum_ = d;
      count_ = 1;
    }
    return 0;
  }
  const uint64_t t2 = t2_;
  if (4 * d < t2) {
    reset();
    return -1;
  }
  if (4 * d < 3 * t2) return 1;
  if (4 * d < 5 * t2) {
    int32_t delta = ((int32_t)dur - (int32_t)t2_) / (1 << kTrackShift);
    t2_ = (uint32_t)((int32_t)t2_ + delta);
    return 2;
  }
  reset();
  return -1;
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

void VlcRx::reset() {
  sync_.reset();
  resetChain();
}

RxResult VlcRx::onPulse(uint8_t level, uint32_t durUs) {
  int n = sync_.onPulse(durUs);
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
