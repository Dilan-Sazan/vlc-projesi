// Cerceve yapisi (rapor Sekil 2), host/vlc/frame.py ile ayni:
//   | 0xAA 0xAA | 0x7E | tur | sira | uzunluk | yuk (0..64 B) | CRC-16 (once yuksek bayt) |
// CRC; tur, sira, uzunluk ve yuk uzerinden hesaplanir. FEC acikken onsoz ve SFD
// kodlanmaz, kalan her bayt iki Hamming(7,4) kod sozcugu (once yuksek nibble) olur.
// Tum alanlar MSB once gonderilir.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vlc {

constexpr uint8_t kPreambleByte = 0xAA;
constexpr uint8_t kPreambleLen = 2;
constexpr uint8_t kSfd = 0x7E;
constexpr uint8_t kTypeData = 0x01;
constexpr uint8_t kTypeAck = 0x02;
constexpr uint8_t kTypeNack = 0x03;
constexpr uint8_t kMaxPayload = 64;
constexpr uint8_t kHeaderLen = 3;
constexpr size_t kMaxBodyLen = kHeaderLen + kMaxPayload + 2;              // 69 bayt
constexpr size_t kMaxFrameBits = (kPreambleLen + 1) * 8 + kMaxBodyLen * 14;  // 990 bit
constexpr size_t kMaxFrameBytes = (kMaxFrameBits + 7) / 8;                 // 124 bayt

inline uint8_t getBit(const uint8_t* buf, size_t i) { return (buf[i >> 3] >> (7 - (i & 7))) & 1; }

// Cerceveyi bit dizisi olarak 'out'a (en az kMaxFrameBytes) MSB-once paketler.
// Yazilan bit sayisini, hata durumunda 0 dondurur.
size_t buildFrameBits(uint8_t type, uint8_t seq, const uint8_t* payload, uint8_t len, bool fec, uint8_t* out);

enum RxResult : uint8_t { RX_NONE = 0, RX_FRAME_OK = 1, RX_BAD_CRC = 2, RX_BAD_HEADER = 3 };

// Bit bit beslenen cerceve alicisi: SFD arar, basligi ve govdeyi okur, CRC denetler.
class FrameReceiver {
 public:
  explicit FrameReceiver(bool fec = false) : fec_(fec) { reset(); }

  void setFec(bool fec) { fec_ = fec; reset(); }
  bool fec() const { return fec_; }
  void reset();
  bool hunting() const { return state_ == HUNT; }

  RxResult pushBit(uint8_t bit);

  // Son tamamlanan cerceve (RX_FRAME_OK veya RX_BAD_CRC sonrasi gecerli)
  uint8_t type() const { return buf_[0]; }
  uint8_t seq() const { return buf_[1]; }
  uint8_t length() const { return buf_[2]; }
  const uint8_t* payload() const { return buf_ + kHeaderLen; }
  uint16_t corrected() const { return corrected_; }

 private:
  enum State : uint8_t { HUNT, HEADER, BODY };
  int pushByteBit(uint8_t bit);  // bayt tamamlanirsa bayti, aksi halde -1

  bool fec_;
  State state_;
  uint8_t shift_;
  uint8_t acc_;
  uint8_t nbits_;
  int8_t hi_;
  uint8_t buf_[kMaxBodyLen];
  uint8_t pos_;
  uint8_t need_;
  uint16_t corrected_;
};

}  // namespace vlc
