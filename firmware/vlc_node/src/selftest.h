#pragma once
#include <Print.h>

namespace vlc {

// Protokol cekirdegini (CRC, Hamming, cerceve, Manchester alici zinciri) donanimsiz test eder.
// Beklenen degerler host/vlc Python referansindan uretilmistir.
// Donus: basarisiz test sayisi.
int runSelfTest(Print& out);

}  // namespace vlc
