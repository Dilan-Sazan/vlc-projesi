// Fiziksel katman: LED'i donanim zamanlayicisiyla cip cip surer (Manchester), fotodiyot
// karsilastirici cikisindaki her kenarda biten darbenin seviyesini ve suresini kuyruga koyar.
// Kuyruk loop() icinden popPulse() ile bosaltilip VlcRx'e verilir.
//
// Varsayilan tam cift yonlu: her LED karsi tarafin fotodiyotuna bakar, gonderim surerken de alinir.
// setRxDuringTx(false) ile yari cift yonlu calisilir (gonderim surerken alinan kenarlar yok sayilir).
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

// nbits bitlik diziyi (MSB once paketli) secilen modulasyonun slotlarina cevirip gonderir
// (Manchester ve OOK'ta sona '1' durdurma slotu eklenir), sonra LED soner. Onceki gonderim bitmediyse false.
// mod: vlc::Mod (manchester.h)
bool sendBits(const uint8_t* bits, size_t nbits, uint8_t mod = 0);
bool txBusy();

// false: gonderim surerken alinan kenarlari yok say (kendi isigini goren duzenekler icin)
void setRxDuringTx(bool enable);
bool rxDuringTx();

// Kuyruktan bir darbe alir: level = biten darbenin seviyesi (1 = isik), durUs = suresi.
bool popPulse(uint8_t* level, uint32_t* durUs);
uint32_t rxOverflows();
// Acilistan beri alici pininde gorulen kenar sayisi (tani icin)
uint32_t rxEdges();
// Zamanlayici kesmesi sayisi (tani icin)
uint32_t txTicks();

}  // namespace phy
}  // namespace vlc
