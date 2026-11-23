"""Cerceve olusturma ve bit akisi uzerinden cerceve alma.

Cerceve (rapor Sekil 2):
    | 0xAA 0xAA | 0x7E | tur | sira | uzunluk | yuk (0..64 B) | CRC-16 (2 B, once yuksek bayt) |
CRC; tur, sira, uzunluk ve yuk uzerinden hesaplanir.
FEC acikken onsoz ve SFD kodlanmaz; geri kalan her bayt iki Hamming(7,4)
kod sozcugu olarak (once yuksek nibble) gonderilir.
Tum alanlar en anlamli bit once gonderilir.
"""

from .crc16 import crc16
from .hamming74 import ENC, DEC

PREAMBLE = b"\xAA\xAA"
SFD = 0x7E
TYPE_DATA, TYPE_ACK, TYPE_NACK = 0x01, 0x02, 0x03
VALID_TYPES = (TYPE_DATA, TYPE_ACK, TYPE_NACK)
MAX_PAYLOAD = 64
HEADER_LEN = 3


def bytes_to_bits(data):
    return [(b >> (7 - i)) & 1 for b in data for i in range(8)]


def bits_to_bytes(bits):
    """Bitleri MSB-once baytlara paketler (son bayt sifirla doldurulur)."""
    out = bytearray((len(bits) + 7) // 8)
    for i, bit in enumerate(bits):
        if bit:
            out[i // 8] |= 0x80 >> (i % 8)
    return bytes(out)


def build_frame_bits(ftype, seq, payload, fec=False):
    payload = bytes(payload)
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("yuk en fazla 64 bayt olabilir")
    body = bytes([ftype, seq & 0xFF, len(payload)]) + payload
    body += crc16(body).to_bytes(2, "big")
    bits = bytes_to_bits(PREAMBLE + bytes([SFD]))
    if not fec:
        return bits + bytes_to_bits(body)
    for b in body:
        for nib in (b >> 4, b & 0x0F):
            cw = ENC[nib]
            bits += [(cw >> (6 - i)) & 1 for i in range(7)]
    return bits


# Alici durumlari
HUNT, HEADER, BODY = 0, 1, 2
# Donus durumlari
NONE, FRAME_OK, BAD_CRC, BAD_HEADER = 0, 1, 2, 3


class FrameReceiver:
    """Bit bit beslenen cerceve alicisi. firmware/vlc_node/src/frame.cpp ile aynidir."""

    def __init__(self, fec=False):
        self.fec = fec
        self.reset()

    def reset(self):
        self.state = HUNT
        self.shift = 0
        self._acc = 0
        self._nbits = 0
        self._hi = None
        self.buf = bytearray()
        self.need = HEADER_LEN
        self.corrected = 0

    @property
    def hunting(self):
        return self.state == HUNT

    def _push_byte_bit(self, bit):
        """Bir bit ekler; bir bayt tamamlanirsa bayti, aksi hlde None dondurur."""
        self._acc = (self._acc << 1) | bit
        self._nbits += 1
        if not self.fec:
            if self._nbits == 8:
                b, self._acc, self._nbits = self._acc, 0, 0
                return b
            return None
        if self._nbits == 7:
            d = DEC[self._acc]
            self._acc, self._nbits = 0, 0
            if d & 0x10:
                self.corrected += 1
            nib = d & 0x0F
            if self._hi is None:
                self._hi = nib
                return None
            b = (self._hi << 4) | nib
            self._hi = None
            return b
        return None

    def push_bit(self, bit):
        if self.state == HUNT:
            self.shift = ((self.shift << 1) | bit) & 0xFF
            if self.shift == SFD:
                self.state = HEADER
                self._acc, self._nbits, self._hi = 0, 0, None
                self.buf = bytearray()
                self.need = HEADER_LEN
                self.corrected = 0
            return NONE

        b = self._push_byte_bit(bit)
        if b is None:
            return NONE
        self.buf.append(b)
        if len(self.buf) < self.need:
            return NONE

        if self.state == HEADER:
            ftype, _, length = self.buf
            if ftype not in VALID_TYPES or length > MAX_PAYLOAD:
                self.state, self.shift = HUNT, 0
                return BAD_HEADER
            self.state = BODY
            self.need = HEADER_LEN + length + 2
            return NONE

        # BODY tamamlandi
        self.state, self.shift = HUNT, 0
        body, rx_crc = bytes(self.buf[:-2]), int.from_bytes(self.buf[-2:], "big")
        self.type, self.seq, self.length = body[0], body[1], body[2]
        self.payload = body[3:]
        return FRAME_OK if crc16(body) == rx_crc else BAD_CRC
