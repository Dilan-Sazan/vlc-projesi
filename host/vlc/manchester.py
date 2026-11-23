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


ACQ_PULSES = 8   # kilitlenmek icin gereken ardisik tutarli uzun darbe sayisi
TRACK_SHIFT = 4  # kilitliyken t2 += (sure - t2) / 2^4 ile yavas izleme


class ChipSync:
    """Onsozden cip suresini kestirir, sonraki darbeleri 1 veya 2 cipe cevirir.

    0xAA onsozu Manchester'da 2*Tc uzunlugunda darbeler uretir; bu darbelerin
    ortalamasi t2 = 2*Tc olarak alinir; kilitlendikten sonra her uzun darbeyle
    t2 yavasca guncellenir (saat kaymasi ve isik kosulu degisimi icin). Kararlar:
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
        self._sum = 0
        self._count = 0

    def on_pulse(self, dur):
        """Donus: cip sayisi (0, 1, 2) veya senkron kaybinda -1."""
        if not self.locked:
            if self._count and abs(4 * dur * self._count - 4 * self._sum) <= self._sum:
                self._sum += dur
                self._count += 1
                if self._count >= ACQ_PULSES:
                    self.t2 = self._sum // self._count
                    self.locked = True
            else:
                self._sum, self._count = dur, 1
            return 0
        if 4 * dur < self.t2:
            self.reset()
            return -1
        if 4 * dur < 3 * self.t2:
            return 1
        if 4 * dur < 5 * self.t2:
            self.t2 += int((dur - self.t2) / (1 << TRACK_SHIFT))
            return 2
        self.reset()
        return -1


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
        n = self.sync.on_pulse(dur)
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
