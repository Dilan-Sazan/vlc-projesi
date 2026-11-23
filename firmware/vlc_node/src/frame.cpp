#include "frame.h"

#include <string.h>

#include "crc16.h"
#include "hamming74.h"

namespace vlc {

namespace {

struct BitWriter {
  uint8_t* out;
  size_t n;
  void put(uint8_t bit) {
    if ((n & 7) == 0) out[n >> 3] = 0;
    if (bit) out[n >> 3] |= (uint8_t)(0x80 >> (n & 7));
    n++;
  }
  void putBits(uint8_t value, int count) {
    for (int i = count - 1; i >= 0; i--) put((value >> i) & 1);
  }
};

}  // namespace

size_t buildFrameBits(uint8_t type, uint8_t seq, const uint8_t* payload, uint8_t len, bool fec, uint8_t* out) {
  if (len > kMaxPayload) return 0;
  uint8_t body[kMaxBodyLen];
  body[0] = type;
  body[1] = seq;
  body[2] = len;
  if (len) memcpy(body + kHeaderLen, payload, len);
  uint16_t crc = crc16(body, kHeaderLen + len);
  body[kHeaderLen + len] = (uint8_t)(crc >> 8);
  body[kHeaderLen + len + 1] = (uint8_t)(crc & 0xFF);
  size_t bodyLen = kHeaderLen + len + 2;

  BitWriter w{out, 0};
  for (int i = 0; i < kPreambleLen; i++) w.putBits(kPreambleByte, 8);
  w.putBits(kSfd, 8);
  for (size_t i = 0; i < bodyLen; i++) {
    if (fec) {
      w.putBits(hammingEncode(body[i] >> 4), 7);
      w.putBits(hammingEncode(body[i] & 0x0F), 7);
    } else {
      w.putBits(body[i], 8);
    }
  }
  return w.n;
}

void FrameReceiver::reset() {
  state_ = HUNT;
  shift_ = 0;
  acc_ = 0;
  nbits_ = 0;
  hi_ = -1;
  pos_ = 0;
  need_ = kHeaderLen;
  corrected_ = 0;
}

int FrameReceiver::pushByteBit(uint8_t bit) {
  acc_ = (uint8_t)((acc_ << 1) | bit);
  nbits_++;
  if (!fec_) {
    if (nbits_ < 8) return -1;
    int b = acc_;
    acc_ = 0;
    nbits_ = 0;
    return b;
  }
  if (nbits_ < 7) return -1;
  bool fixed;
  uint8_t nib = hammingDecode(acc_, &fixed);
  acc_ = 0;
  nbits_ = 0;
  if (fixed) corrected_++;
  if (hi_ < 0) {
    hi_ = (int8_t)nib;
    return -1;
  }
  int b = (hi_ << 4) | nib;
  hi_ = -1;
  return b;
}

RxResult FrameReceiver::pushBit(uint8_t bit) {
  if (state_ == HUNT) {
    shift_ = (uint8_t)((shift_ << 1) | bit);
    if (shift_ == kSfd) {
      state_ = HEADER;
      acc_ = 0;
      nbits_ = 0;
      hi_ = -1;
      pos_ = 0;
      need_ = kHeaderLen;
      corrected_ = 0;
    }
    return RX_NONE;
  }

  int b = pushByteBit(bit);
  if (b < 0) return RX_NONE;
  buf_[pos_++] = (uint8_t)b;
  if (pos_ < need_) return RX_NONE;

  if (state_ == HEADER) {
    uint8_t type = buf_[0], len = buf_[2];
    bool typeOk = type == kTypeData || type == kTypeAck || type == kTypeNack;
    if (!typeOk || len > kMaxPayload) {
      state_ = HUNT;
      shift_ = 0;
      return RX_BAD_HEADER;
    }
    state_ = BODY;
    need_ = (uint8_t)(kHeaderLen + len + 2);
    return RX_NONE;
  }

  // Govde tamamlandi
  state_ = HUNT;
  shift_ = 0;
  size_t n = pos_ - 2;
  uint16_t rxCrc = (uint16_t)((buf_[n] << 8) | buf_[n + 1]);
  return crc16(buf_, n) == rxCrc ? RX_FRAME_OK : RX_BAD_CRC;
}

}  // namespace vlc
