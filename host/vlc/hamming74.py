"""Hamming(7,4) kodlayici / cozucu.

Kod sozcugu bit sirasi (MSB'den LSB'ye, konum 1..7):  p1 p2 d1 p3 d2 d3 d4
    p1 = d1^d2^d4,  p2 = d1^d3^d4,  p3 = d2^d3^d4
Nibble'da d1 en anlamli bittir. Sendrom (s3 s2 s1) hatali bitin konumunu verir.
"""


def encode_nibble(d):
    d1, d2, d3, d4 = (d >> 3) & 1, (d >> 2) & 1, (d >> 1) & 1, d & 1
    p1 = d1 ^ d2 ^ d4
    p2 = d1 ^ d3 ^ d4
    p3 = d2 ^ d3 ^ d4
    return (p1 << 6) | (p2 << 5) | (d1 << 4) | (p3 << 3) | (d2 << 2) | (d3 << 1) | d4


ENC = [encode_nibble(n) for n in range(16)]


def decode_codeword(cw):
    """7 bitlik kod sozcugunu cozer. Donus: (nibble, duzeltildi_mi)."""
    c = [(cw >> (7 - pos)) & 1 for pos in range(1, 8)]  # c[0] = konum 1
    s1 = c[0] ^ c[2] ^ c[4] ^ c[6]
    s2 = c[1] ^ c[2] ^ c[5] ^ c[6]
    s3 = c[3] ^ c[4] ^ c[5] ^ c[6]
    syn = (s3 << 2) | (s2 << 1) | s1
    corrected = False
    if syn:
        cw ^= 1 << (7 - syn)
        corrected = True
    d1 = (cw >> 4) & 1
    d2 = (cw >> 2) & 1
    d3 = (cw >> 1) & 1
    d4 = cw & 1
    return (d1 << 3) | (d2 << 2) | (d3 << 1) | d4, corrected


# 128 elemanli cozum tablosu: deger = nibble | (duzeltildi << 4)
DEC = []
for _cw in range(128):
    _n, _c = decode_codeword(_cw)
    DEC.append(_n | (0x10 if _c else 0))
