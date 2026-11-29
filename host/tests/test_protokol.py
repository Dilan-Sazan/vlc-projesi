import random
import unittest

from vlc.crc16 import crc16
from vlc.hamming74 import ENC, decode_codeword
from vlc import frame as F
from vlc.manchester import encode, chips_to_pulses, VlcRx


def frame_pulses(ftype, seq, payload, fec, tc=100, flip=()):
    bits = F.build_frame_bits(ftype, seq, payload, fec)
    for i in flip:
        bits[i] ^= 1
    # Bosta hat (uzun dusuk darbe) + cerceve
    return [(0, 50_000)] + chips_to_pulses(encode(bits), tc)


def run_rx(rx, pulses):
    results = []
    for level, dur in pulses:
        r = rx.on_pulse(level, dur)
        if r != F.NONE:
            results.append(r)
    return results


class TestCrc(unittest.TestCase):
    def test_check_value(self):
        self.assertEqual(crc16(b"123456789"), 0x29B1)

    def test_detects_single_bit_errors(self):
        data = bytearray(b"VLC test verisi")
        ref = crc16(data)
        for i in range(len(data) * 8):
            data[i // 8] ^= 0x80 >> (i % 8)
            self.assertNotEqual(crc16(data), ref)
            data[i // 8] ^= 0x80 >> (i % 8)


class TestHamming(unittest.TestCase):
    def test_roundtrip_and_single_error_correction(self):
        for n in range(16):
            self.assertEqual(decode_codeword(ENC[n]), (n, False))
            for pos in range(7):
                self.assertEqual(decode_codeword(ENC[n] ^ (1 << pos)), (n, True))

    def test_min_distance_is_3(self):
        d = min(bin(ENC[a] ^ ENC[b]).count("1") for a in range(16) for b in range(a + 1, 16))
        self.assertEqual(d, 3)


class TestFrameLengths(unittest.TestCase):
    """Rapor Tablo 9'daki cerceve uzunluklari."""

    def test_lengths(self):
        cases = [(16, False, 192), (64, False, 576), (16, True, 318), (64, True, 990)]
        for n, fec, expected in cases:
            self.assertEqual(len(F.build_frame_bits(F.TYPE_DATA, 0, bytes(n), fec)), expected)

    def test_ack_is_8_bytes(self):
        self.assertEqual(len(F.build_frame_bits(F.TYPE_ACK, 0, b"")), 64)


class TestRxChain(unittest.TestCase):
    def check_ok(self, rx, payload, seq=7):
        self.assertEqual(rx.frame.type, F.TYPE_DATA)
        self.assertEqual(rx.frame.seq, seq)
        self.assertEqual(rx.frame.payload, payload)

    def test_clean_link(self):
        for fec in (False, True):
            for n in (0, 1, 16, 64):
                payload = bytes(random.Random(n).randrange(256) for _ in range(n))
                rx = VlcRx(fec)
                self.assertEqual(run_rx(rx, frame_pulses(F.TYPE_DATA, 7, payload, fec)), [F.FRAME_OK])
                self.check_ok(rx, payload)

    def test_back_to_back_frames(self):
        rx = VlcRx()
        pulses = []
        for seq in range(5):
            pulses += frame_pulses(F.TYPE_DATA, seq, bytes([seq]) * 10, False)
        self.assertEqual(run_rx(rx, pulses), [F.FRAME_OK] * 5)

    def _bozuk_kanal(self, jitter_us, skew_us, n=200, seed=1):
        """n cerceveyi rastgele kenar titresimi (+/-jitter_us) ve karsilastirici asimetrisiyle
        (yuksek darbeler skew_us kisa, dusukler uzun) alir; dogru cozulen cerceve sayisini dondurur."""
        rng = random.Random(seed)
        payload = b"Merhaba, isik uzerinden veri!" * 2
        ok = 0
        for _ in range(n):
            pulses = [(lv, d + (-skew_us if lv else skew_us)) for lv, d in frame_pulses(F.TYPE_DATA, 7, payload, False)]
            t, edges = 0, [0]
            for _, d in pulses:
                t += d
                edges.append(t + rng.uniform(-jitter_us, jitter_us))
            bozuk = [(lv, edges[i + 1] - edges[i]) for i, (lv, _) in enumerate(pulses)]
            rx = VlcRx()
            if run_rx(rx, bozuk) == [F.FRAME_OK] and rx.frame.payload == payload:
                ok += 1
        return ok

    def test_edge_jitter(self):
        """Kenar titresimi (Tc = 100 us). +/-%10 Tc'de kayipsiz. +/-%20 Tc (darbe suresi +/-%40 Tc sapar)
        asiri bir durumdur: asimetri kestirimi bu gurultuden etkilendiginden en az %95 cerceve beklenir."""
        self.assertEqual(self._bozuk_kanal(10, 0), 200)
        self.assertGreaterEqual(self._bozuk_kanal(20, 0), 190)

    def test_comparator_skew(self):
        """Karsilastirici asimetrisi (LM358'de olculen: yuksek darbe kisa, dusuk uzun). Telafi olmadan
        %25'in ustu cozulemez; onsozden kestirilip izlendigi icin %35'te bile kayipsiz olmali."""
        self.assertEqual(self._bozuk_kanal(0, 35), 200)
        self.assertEqual(self._bozuk_kanal(10, 25), 200)
        self.assertGreaterEqual(self._bozuk_kanal(20, 15), 190)

    def test_other_chip_rates(self):
        for tc in (25, 50, 200, 500):  # 40, 20, 5, 2 kcip/s
            rx = VlcRx()
            self.assertEqual(run_rx(rx, frame_pulses(F.TYPE_DATA, 7, b"abc", False, tc=tc)), [F.FRAME_OK])

    def test_crc_rejects_bit_error_without_fec(self):
        rx = VlcRx(False)
        # 24 onsoz/SFD + 24 baslik bitinden sonra yukte bir bit hatasi
        self.assertEqual(run_rx(rx, frame_pulses(F.TYPE_DATA, 7, b"abcdef", False, flip=[60])), [F.BAD_CRC])

    def test_hamming_corrects_one_error_per_codeword(self):
        payload = bytes(range(64))
        n_bits = len(F.build_frame_bits(F.TYPE_DATA, 7, payload, True))
        flips = [24 + 7 * k + (k % 7) for k in range((n_bits - 24) // 7)]
        rx = VlcRx(True)
        self.assertEqual(run_rx(rx, frame_pulses(F.TYPE_DATA, 7, payload, True, flip=flips)), [F.FRAME_OK])
        self.check_ok(rx, payload)
        self.assertEqual(rx.frame.corrected, len(flips))

    def test_idle_between_frames_counts_no_sync_loss(self):
        rx = VlcRx()
        run_rx(rx, frame_pulses(F.TYPE_DATA, 1, b"x", False) * 3)
        self.assertEqual(rx.sync_losses, 0)
        self.assertEqual(rx.violations, 0)


if __name__ == "__main__":
    unittest.main()
