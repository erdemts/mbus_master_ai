/*
 * mbus_protocol.h - ortak M-Bus cekirdegine yonlendirme.
 *
 * Cekirdek (mbus_aux / mbus_protocol / lwrb / commands) artik tek kaynaktan gelir:
 * innoteknoloji/mbus-lib, submodule external/mbus-lib (2026-09-21). Buradaki eski kopya kaldirildi.
 * Goreli yol bilincli: tuketicilerin include ayari (yalniz <repo>/include) degismez.
 * Cekirdekte degisiklik mbus-lib'de yapilir, burada yalniz submodule pini guncellenir.
 */
#ifndef MBUS_MASTER_FWD_MBUS_PROTOCOL_H
#define MBUS_MASTER_FWD_MBUS_PROTOCOL_H

#include "../../external/mbus-lib/mbus/include/mbus_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif
/* Eski nt750 API (cekirdekte yok; tanim src/nt750/nt750_bcd_compat.c, yalniz NT750). */
unsigned int dec_to_bcd(unsigned int dec);
unsigned int bcd_to_dec(unsigned int bcd);
#ifdef __cplusplus
}
#endif

#endif /* MBUS_MASTER_FWD_MBUS_PROTOCOL_H */
