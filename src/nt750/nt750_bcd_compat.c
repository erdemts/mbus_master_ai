/*
 * nt750_bcd_compat.c - eski nt750 cekirdek API'si: dec_to_bcd / bcd_to_dec.
 *
 * Bu iki fonksiyon eski src/nt750/mbus_protocol.c icindeydi; ortak cekirdekte (innoteknoloji/mbus-lib)
 * yoklar, cunku dec_to_bcd mbus_master'in kendi sinirli donusumune (mbus_master_dec_to_bcd) baglidir.
 * API aynen korunur; govdeler 106e63f'teki haliyle ayni.
 */
#include "mbus_master/mbus_master.h"
#include "mbus_master/mbus_protocol.h"

unsigned int dec_to_bcd(unsigned int dec) {
	return mbus_master_dec_to_bcd(dec);
}

unsigned int bcd_to_dec(unsigned int bcd) {
	unsigned int dec = 0;
	unsigned int multiplier = 1;
	while (bcd > 0) {
		dec += (bcd & 0x0F) * multiplier;
		bcd >>= 4;
		multiplier *= 10;
	}
	return dec;
}
