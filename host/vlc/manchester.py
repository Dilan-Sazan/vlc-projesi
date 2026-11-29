"""Manchester kodlama ve darbe surelerinden bit geri kazanimi.

Gosterim (rapor 6.2): 1 = yuksekten dusuge (cipler 1,0), 0 = dusukten yuksege (0,1).

Verici: cerceve bitleri -> cipler; sonuna her zaman tek bir '1' durdurma cipi
eklenir, ardindan hat bosta '0' (LED sonuk) kalir. Durdurma cipi, son veri
cipinin bir kenarla bitmesini, boylece alicinin onu olcebilmesini saglar.

Alici zinciri (firmware'deki VlcRx ile ayni):
    darbe (seviye, sure_us) -> ChipSync -> cipler -> ManchesterBits -> bitler -> FrameReceiver
"""

from .frame import FrameReceiver, NONE


def encode(bits):
    chips = []
    for b in bits:
        chips += (1, 0) if b else (0, 1)
    chips.append(1)  # durdurma cipi
    return chips


def chips_to_pulses(chips, tc_us):
    """Cip dizisini (seviye, sure_us) darbelerine cevirir (simulasyon icin)."""
    pulses = []
    level, run = chips[0], 0
    for c in chips:
        if c == level:
            run += 1
        else:
            pulses.append((level, run * tc_us))
            level, run = c, 1
    pulses.append((level, run * tc_us))
    return pulses


def _tdiv(a, b):
    """C/C++ gibi sifira dogru yuvarlayan tamsayi bolme."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


ACQ_PERIODS = 4  # kilitlenmek icin gereken ardisik tutarli periyot (yuksek + dusuk darbe)
TRACK_SHIFT = 4  # kilitliyken t2 += (sure - t2) / 2^4 ile yavas izleme


class ChipSync:
    """Onsozden cip suresini ve darbe asimetrisini kestirir, darbeleri 1 veya 2 cipe cevirir.

    0xAA onsozu Manchester'da 2*Tc yuksek + 2*Tc dusuk darbeler uretir. Periyot
    (yuksek + ardindan gelen dusuk = 4*Tc) karsilastiricinin yuksek/dusuk asimetrisinden
    etkilenmez; t2 = periyot/2 alinir. Yuksek darbelerin t2'den kisaligi asimetridir (skew);
    kilitlendikten sonra yuksek darbelere skew eklenir, dusuklerden cikarilir ve her darbenin
    karar hatasiyla skew 1/16 adimla guncellenir (firmware ile ayni tamsayi aritmetigi). Kararlar:
        sure < 0,5 Tc  -> parazit, senkron kaybi
        sure < 1,5 Tc  -> 1 cip
        sure < 2,5 Tc  -> 2 cip
        aksi hlde      -> senkron kaybi (bosta hat veya hata)
    """

    def __init__(self):
        self.reset()

    def reset(self):
        self.locked = False
        self.t2 = 0
        self.skew16 = 0
        self._last_high = 0
        self._sum = 0
        self._high_sum = 0
        self._count = 0

    def on_pulse(self, level, dur):
        """Donus: cip sayisi (0, 1, 2) veya senkron kaybinda -1."""
        if not self.locked:
            if level:
                self._last_high = dur
                return 0
            if not self._last_high:
                return 0
            period, high = self._last_high + dur, self._last_high
            self._last_high = 0
            if self._count and 8 * abs(period * self._count - self._sum) <= self._sum:
                self._sum += period
                self._high_sum += high
                self._count += 1
                if self._count >= ACQ_PERIODS:
                    self.t2 = self._sum // (2 * self._count)
                    self.skew16 = self.t2 * 16 - (self._high_sum * 16) // self._count
                    self.locked = True
            else:
                self._sum, self._high_sum, self._count = period, high, 1
            return 0
        skew = _tdiv(self.skew16, 16)
        d = max(0, dur + (skew if level else -skew))
        if 4 * d < self.t2:
            self.reset()
            return -1
        if 4 * d < 3 * self.t2:
            n = 1
        elif 4 * d < 5 * self.t2:
            n = 2
        else:
            self.reset()
            return -1
        e16 = d * 16 - n * self.t2 * 8
        self.skew16 += _tdiv(-e16 if level else e16, 16)
        if n == 2:
            self.t2 += _tdiv(d - self.t2, 1 << TRACK_SHIFT)
        return n

    @property
    def skew(self):
        return _tdiv(self.skew16, 16)


NO_BIT, SLIP, VIOLATION = -1, -2, -3


class ManchesterBits:
    """Cip ciftlerini bite cevirir. Gecersiz cift (00/11) avda faz kaydirir,
    cerceve icinde ise Manchester ihlali olarak bildirilir."""

    def __init__(self):
        self.reset()

    def reset(self):
        self.pending = None

    def push_chip(self, chip, allow_slip):
        if self.pending is None:
            self.pending = chip
            return NO_BIT
        first, self.pending = self.pending, None
        if first != chip:
            return first
        if allow_slip:
            self.pending = chip
            return SLIP
        return VIOLATION


class VlcRx:
    """Tam alici zinciri. on_pulse() bir FrameReceiver durum kodu dondurur."""

    def __init__(self, fec=False):
        self.sync = ChipSync()
        self.bits = ManchesterBits()
        self.frame = FrameReceiver(fec)
        self.sync_losses = 0
        self.violations = 0

    def _reset_chain(self):
        self.bits.reset()
        self.frame.reset()

    def on_pulse(self, level, dur):
        n = self.sync.on_pulse(level, dur)
        if n < 0:
            if not self.frame.hunting:
                self.sync_losses += 1
            self._reset_chain()
            return NONE
        result = NONE
        for _ in range(n):
            bit = self.bits.push_chip(level, self.frame.hunting)
            if bit == VIOLATION:
                self.violations += 1
                self._reset_chain()
                continue
            if bit < 0:
                continue
            r = self.frame.push_bit(bit)
            if r != NONE:
                result = r
        return result
