"""CRC-16-CCITT (poli 0x1021, baslangic 0xFFFF, yansitma yok, cikis XOR yok).

ESP32 tarafindaki firmware/vlc_node/src/crc16.cpp ile birebir aynidir.
Kontrol degeri: crc16(b"123456789") == 0x29B1
"""

POLY = 0x1021
INIT = 0xFFFF


def _make_table():
    table = []
    for i in range(256):
        c = i << 8
        for _ in range(8):
            c = ((c << 1) ^ POLY) if c & 0x8000 else (c << 1)
            c &= 0xFFFF
        table.append(c)
    return table


TABLE = _make_table()


def crc16(data, crc=INIT):
    for b in data:
        crc = ((crc << 8) & 0xFFFF) ^ TABLE[((crc >> 8) ^ b) & 0xFF]
    return crc
