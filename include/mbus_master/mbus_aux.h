/*
 * mbus_aux.h - ortak M-Bus cekirdegine yonlendirme.
 *
 * Cekirdek (mbus_aux / mbus_protocol / lwrb / commands) artik tek kaynaktan gelir:
 * innoteknoloji/mbus-lib, submodule external/mbus-lib (2026-09-21). Buradaki eski kopya kaldirildi.
 * Goreli yol bilincli: tuketicilerin include ayari (yalniz <repo>/include) degismez.
 * Cekirdekte degisiklik mbus-lib'de yapilir, burada yalniz submodule pini guncellenir.
 */
#ifndef MBUS_MASTER_FWD_MBUS_AUX_H
#define MBUS_MASTER_FWD_MBUS_AUX_H

/* Once kardes yonlendirme basligi: eski mbus_aux.h mbus_protocol.h'yi (dec_to_bcd/bcd_to_dec
 * bildirimleri dahil) disari aciyordu; ayni gorunurluk korunur. */
#include "mbus_protocol.h"
#include "../../external/mbus-lib/mbus/include/mbus_aux.h"

#endif /* MBUS_MASTER_FWD_MBUS_AUX_H */
