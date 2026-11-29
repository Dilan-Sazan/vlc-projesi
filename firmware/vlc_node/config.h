// Dugum pin ve varsayilan ayarlari. Iki dugum ayni yazilimi ve ayni baglantilari kullanir:
// her dugumde bir LED verici ve bir fotodiyot alici vardir (A'nin LED'i -> B'nin fotodiyotu, tersi de geri kanal).
#pragma once

// Verici: 2N2222 tabanina 1 kOhm uzerinden
#define PIN_LED_TX 25
// Alici: LM358 karsilastirici cikisi, 1k ust / 4,7k alt bolucu uzerinden (~2,6 V lojik)
#define PIN_RX_DIGITAL 26
// Alici: LM358 yukseltec analog cikisi (SNR olcumu). ADC1 kanali olmali (GPIO 32-39).
#define PIN_RX_ANALOG 34
// Karsilastirici esigi: esik bolucusu orta noktasi, 10k seri direncle (yalniz olcum/ayar icin, ADC1)
#define PIN_THRESHOLD 35

// Karsilastirici cikisi isik varken DUSUK ise 1 yapin
#define RX_INVERTED 0

#define SERIAL_BAUD 115200
#define DEFAULT_CHIP_RATE 10000  // cip/s (10 kcip/s = 5 kbit/s ham)
