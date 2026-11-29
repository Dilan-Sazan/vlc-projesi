// Fiziksel katman: LED'i donanim zamanlayicisiyla cip cip surer (Manchester), fotodiyot
// karsilastirici cikisindaki her kenarda biten darbenin seviyesini ve suresini kuyruga koyar.
// Kuyruk loop() icinden popPulse() ile bosaltilip VlcRx'e verilir.
//
// Yari cift yonlu: gonderim surerken alinan kenarlar (kendi LED'inin yansimasi) yok sayilir.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace vlc {
namespace phy {

constexpr uint32_t kMinChipRate = 500;
constexpr uint32_t kMaxChipRate = 50000;

// Pinler 0..31 araliginda olmali (dogrudan GPIO yazmaci kullanilir). Basarisizsa false.
bool begin(uint8_t txPin, uint8_t rxPin, bool rxInverted, uint32_t chipRate);

// Gonderim surmuyorsa cip hizini degistirir (cip/s).
bool setChipRate(uint32_t chipRate);
uint32_t chipRate();

// nbits bitlik diziyi (MSB once paketli) Manchester ciplerine cevirip gonderir; sona bir '1'
// durdurma cipi eklenir, sonra LED soner. Onceki gonderim bitmediyse false.
bool sendBits(const uint8_t* bits, size_t nbits);
bool txBusy();

// Kuyruktan bir darbe alir: level = biten darbenin seviyesi (1 = isik), durUs = suresi.
bool popPulse(uint8_t* level, uint32_t* durUs);
uint32_t rxOverflows();
// Acilistan beri alici pininde gorulen kenar sayisi (tani icin)
uint32_t rxEdges();
// Zamanlayici kesmesi sayisi (tani icin)
uint32_t txTicks();

}  // namespace phy
}  // namespace vlc
