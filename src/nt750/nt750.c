/**
* \file            mbus_simple.c
* \brief           mbus_master simple library
*/

/*
* ----------------------------------------------------------------------------
*  Copyright (c) 2025, Inno Technology.
*  All Rights Reserved.
*
*  This software and associated documentation files (the "Software") are
*  proprietary to Inno Technology and are provided solely under a
*  non-transferable, non-distributable license. No permission is granted
*  to any person to use, copy, modify, merge, publish, distribute, sublicense,
*  or sell copies of the Software, or to permit persons to whom the Software
*  is furnished, except as expressly authorized in writing by Inno Technology.
*
*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
*  OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
*  FITNESS FOR A PARTICULAR PURPOSE, AND NONINFRINGEMENT. IN NO EVENT SHALL
*  INNO TECHNOLOGY OR ITS AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES, OR OTHER
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
*  FROM, OUT OF, OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
*  IN THE SOFTWARE.
*
*
* This file is part of DEVLIB - development library.
*
* Author:          Erdem Tayfun Salman
* Version:         v1.0.0
* ----------------------------------------------------------------------------
*/

#include "mbus_master/mbus_master.h"
#include "mbus_master/mbus_aux.h"

#define NT750_RSP_UD_RECORD_START 19u
#define NT750_VIF_STD_EXTENSION   0x7Du
#define NT750_VIFE_MBUS_POWER     0x1Au

static int nt750_hex_nibble(uint8_t value) {
	if (value >= (uint8_t)'0' && value <= (uint8_t)'9') {
		return (int)(value - (uint8_t)'0');
	}
	if (value >= (uint8_t)'A' && value <= (uint8_t)'F') {
		return (int)(value - (uint8_t)'A') + 10;
	}
	if (value >= (uint8_t)'a' && value <= (uint8_t)'f') {
		return (int)(value - (uint8_t)'a') + 10;
	}
	return -1;
}

static int nt750_hex_byte(const mbus_master_buffer_t* buffer,
		size_t byte_index, uint8_t* value) {
	const size_t char_index = byte_index * 2u;
	int high;
	int low;

	if (buffer == NULL || buffer->data == NULL || value == NULL ||
		char_index + 1u >= buffer->tail) {
		return 0;
	}
	high = nt750_hex_nibble(buffer->data[char_index]);
	low = nt750_hex_nibble(buffer->data[char_index + 1u]);
	if (high < 0 || low < 0) {
		return 0;
	}
	*value = (uint8_t)((high << 4) | low);
	return 1;
}

static size_t nt750_fixed_data_length(uint8_t dif) {
	static const uint8_t lengths[16] = {
		0u, 1u, 2u, 3u, 4u, 4u, 6u, 8u,
		0u, 1u, 2u, 3u, 4u, 0u, 6u, 0u
	};
	return lengths[dif & 0x0Fu];
}

static mbus_master_res_t nt750_verify_power_readback(
		const mbus_master_buffer_t* buffer, uint32_t expected_secondary_bcd,
		uint16_t expected_manufacturer, mbus_power_status_t expected_power,
		mbus_power_status_t* readback_power) {
	size_t frame_len;
	size_t checksum_index;
	size_t cursor;
	uint8_t value;
	uint8_t checksum = 0u;
	uint8_t power_count = 0u;

	if (buffer == NULL || readback_power == NULL ||
		(expected_power != MBUS_POWER_ON && expected_power != MBUS_POWER_OFF) ||
		buffer->tail == 0u || (buffer->tail & 1u) != 0u) {
		return MBUS_MASTER_ERR_INVALID_READBACK;
	}
	*readback_power = MBUS_POWER_DONT_CHANGE;
	frame_len = buffer->tail / 2u;
	if (frame_len < NT750_RSP_UD_RECORD_START + 2u ||
		!nt750_hex_byte(buffer, 0u, &value) || value != 0x68u ||
		!nt750_hex_byte(buffer, 1u, &value) ||
		(size_t)value + 6u != frame_len) {
		return MBUS_MASTER_ERR_INVALID_READBACK;
	}
	checksum_index = frame_len - 2u;
	for (size_t index = 2u; index < 7u; ++index) {
		uint8_t header;
		if (!nt750_hex_byte(buffer, index, &header)) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
		if ((index == 2u && header != value) ||
			(index == 3u && header != 0x68u) ||
			(index == 4u && header != 0x08u) ||
			(index == 6u && header != 0x72u)) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
	}
	if (!nt750_hex_byte(buffer, frame_len - 1u, &value) || value != 0x16u) {
		return MBUS_MASTER_ERR_INVALID_READBACK;
	}
	for (size_t index = 4u; index < checksum_index; ++index) {
		if (!nt750_hex_byte(buffer, index, &value)) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
		checksum = (uint8_t)(checksum + value);
	}
	if (!nt750_hex_byte(buffer, checksum_index, &value) || value != checksum) {
		return MBUS_MASTER_ERR_INVALID_READBACK;
	}

	{
		uint32_t secondary_bcd = 0u;
		uint16_t manufacturer = 0u;
		for (size_t index = 0u; index < 4u; ++index) {
			if (!nt750_hex_byte(buffer, 7u + index, &value)) {
				return MBUS_MASTER_ERR_INVALID_READBACK;
			}
			secondary_bcd |= (uint32_t)value << (index * 8u);
		}
		if (!nt750_hex_byte(buffer, 11u, &value)) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
		manufacturer = value;
		if (!nt750_hex_byte(buffer, 12u, &value)) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
		manufacturer |= (uint16_t)((uint16_t)value << 8u);
		if (secondary_bcd != expected_secondary_bcd ||
			manufacturer != expected_manufacturer) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
	}

	cursor = NT750_RSP_UD_RECORD_START;
	while (cursor < checksum_index) {
		uint8_t original_dif;
		uint8_t current_dife;
		uint8_t vif;
		uint8_t vife = 0u;
		uint8_t has_vife = 0u;
		uint32_t storage;
		uint8_t storage_shift = 1u;
		size_t data_length;

		if (!nt750_hex_byte(buffer, cursor++, &original_dif)) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
		if (original_dif == 0x2Fu) continue;
		if ((original_dif & 0x0Fu) == 0x0Fu) break;
		storage = (uint32_t)((original_dif >> 6u) & 1u);
		current_dife = original_dif;
		for (uint8_t depth = 0u; (current_dife & 0x80u) != 0u; ++depth) {
			if (depth >= 3u || cursor >= checksum_index ||
				!nt750_hex_byte(buffer, cursor++, &current_dife)) {
				return MBUS_MASTER_ERR_INVALID_READBACK;
			}
			storage |= (uint32_t)(current_dife & 0x0Fu) << storage_shift;
			storage_shift = (uint8_t)(storage_shift + 4u);
		}
		if (cursor >= checksum_index ||
			!nt750_hex_byte(buffer, cursor++, &vif)) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
		if ((vif & 0x80u) != 0u) {
			for (uint8_t depth = 0u;; ++depth) {
				uint8_t current;
				if (depth >= 3u || cursor >= checksum_index ||
					!nt750_hex_byte(buffer, cursor++, &current)) {
					return MBUS_MASTER_ERR_INVALID_READBACK;
				}
				if (!has_vife) {
					vife = (uint8_t)(current & 0x7Fu);
					has_vife = 1u;
				}
				if ((current & 0x80u) == 0u) break;
			}
		}
		data_length = nt750_fixed_data_length(original_dif);
		if ((original_dif & 0x0Fu) == 0x0Du) {
			if (cursor >= checksum_index ||
				!nt750_hex_byte(buffer, cursor++, &value)) {
				return MBUS_MASTER_ERR_INVALID_READBACK;
			}
			data_length = value;
		}
		if (data_length == 0u || cursor + data_length > checksum_index) {
			return MBUS_MASTER_ERR_INVALID_READBACK;
		}
		if ((vif & 0x7Fu) == NT750_VIF_STD_EXTENSION && has_vife &&
			vife == NT750_VIFE_MBUS_POWER && storage == 0u) {
			if (++power_count != 1u || data_length != 1u ||
				!nt750_hex_byte(buffer, cursor, &value) ||
				(value != MBUS_POWER_ON && value != MBUS_POWER_OFF)) {
				return MBUS_MASTER_ERR_INVALID_READBACK;
			}
			*readback_power = (mbus_power_status_t)value;
		}
		cursor += data_length;
	}
	if (power_count != 1u) {
		return MBUS_MASTER_ERR_INVALID_READBACK;
	}
	return (*readback_power == expected_power) ?
		MBUS_MASTER_OK : MBUS_MASTER_ERR_READBACK_MISMATCH;
}

#if (MBUS_MASTER_CFG_NT750_ENABLED)



/**
 * \brief           Get the primary address of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \note            Bu fonksiyon hatta sadece tek bir cihaz oldu�unda kullan�lmal�d�r.
 * 
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_primary_address_pa(mbus_lib_t* mbus_master, mbus_t* nt750) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_PRI_ADDR_PA);
	return res;
}

/**
 * \brief           Get the secondary address of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       primary_address: Primary address of the device
 * 
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_secondary_address_pa(mbus_lib_t* mbus_master, mbus_t* nt750, uint8_t* primary_address) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the primary address of the nt750 structure
	nt750->primary_address = *primary_address;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_SEC_ADDR_PA);
	return res;
}

/**
 * \brief           Get the baudrate of the NT750
 * \bparam[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       device_primary_address: Primary address of the device
 * \return          mbus_master_res_t type indicating the result of the operation
 * 
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_baudrate_pa(mbus_lib_t* mbus_master, mbus_t* nt750, uint8_t* primary_address) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the primary address of the nt750 structure
	nt750->primary_address = *primary_address;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_BAUD_PA);
	return res;
}

/**
 * \brief           Get the firmware version of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 * 
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_calibration_current(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_CALIBRATION_CURRENT);
	return res;
}

/**
 * \brief           Get the customer information of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 * 
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_customer(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_CUSTOMER);
	return res;
}

/**
 * \brief           Get the recovery period of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_recovery_periode(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_RECOVERY_PERIODE);
	return res;
}

/**
 * \brief           Get the over current limit of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_over_current_limit(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_OVERCURR_LIM);
	return res;
}

/**
 * \brief           Get the breaking current limit of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_breaking_current_limit(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_BREAKCURR_LIM);
	return res;
}

/**
 * \brief           Get the recovery try count of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_recovery_try_count(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_RECOVERY_TRY_CNT);
	return res;
}

/**
 * \brief           Get the breaking current compare match count of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_breaking_current_compare_match_count(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_BREAKCURR_COMPARE_MATCH_CNT);
	return res;
}

/**
 * \brief           Get the mbus receiving current treshold of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_mbus_receiving_current_treshold(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_MBUS_RECCURR_TRESHOLD);
	return res;
}

/**
 * \brief           Get the fault record of the NT750
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       Device secondary_address: Secondary address of the device
 * \param[in]       Device password: Password of the device
 * \param[in]       Device manufacturer: Manufacturer of the device
 * \param[in]       Fault group: Fault group to be read (0 - 8)
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_get_fault_record(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint32_t password, uint16_t manufacturer, uint8_t* fault_group) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the secondary address of the nt750 structure
	nt750->secondary_address = secondary_address;
	nt750->password = password;
	nt750->manufacturer = manufacturer;
	nt750->fault_records_group_number = *fault_group;
	res = mbus_master_get(mbus_master, nt750, NT750_GET_FAULT_RECORDS);
	return res;
}

/**
 * \brief           Set the primary address of the NT750 via primary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       primary_address: Pointer to the current primary address
 * \param[in]       new_primary_address: Pointer to the new primary address to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 * \Important Note: Before calling this function, service mode must be set to on
 */
mbus_master_res_t nt750_set_primary_address_pa(mbus_lib_t* mbus_master, mbus_t* nt750, uint8_t* primary_address, uint8_t* new_primary_address) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the primary address of the nt750 structure
	nt750->primary_address = *primary_address;
	nt750->new_primary_address = *new_primary_address;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_PRI_ADDR_PA);
	return res;
}

/**
 * \brief           Set the secondary address of the NT750 via primary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       primary_address: Pointer to the current primary address
 * \param[in]       new_secondary_address: Pointer to the new secondary address to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 * \Important Note: Before calling this function, service mode must be set to on
 */
mbus_master_res_t nt750_set_secondary_address_pa(mbus_lib_t* mbus_master, mbus_t* nt750, uint8_t* primary_address, uint32_t* new_secondary_address) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the primary address of the nt750 structure
	nt750->primary_address = *primary_address;
	nt750->new_secondary_address = *new_secondary_address;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_SEC_ADDR_PA);
	return res;
}

/**
 * \brief           Set the baudrate of the NT750 via primary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       primary_address: Pointer to the current primary address
 * \param[in]       baudrate: Pointer to the new baudrate to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_baudrate_pa(mbus_lib_t* mbus_master, mbus_t* nt750, uint8_t* primary_address, uint8_t* baudrate) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the primary address of the nt750 structure
	nt750->primary_address = *primary_address;
	nt750->baudrate = *baudrate;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_BAUD_PA);
	return res;
}

/**
 * \brief           Set the full identification of the NT750 via primary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       primary_address: Pointer to the current primary address
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       secondary_address: Pointer to the new secondary address to be set
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       generation: Pointer to the generation ID to be set
 * \param[in]       medium: Pointer to the medium type to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 * \Important Note: Before calling this function, service mode must be set to on
 */
mbus_master_res_t nt750_set_full_identification_pa(mbus_lib_t* mbus_master, mbus_t* nt750, uint8_t* primary_address, uint32_t password, uint32_t secondary_address, uint16_t manufacturer, uint8_t* generation, uint8_t* medium) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	// Set the primary address of the nt750 structure
	nt750->primary_address = *primary_address;
	nt750->password = password;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->generation = *generation;
	nt750->medium = *medium;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_FULL_IDENT_PA);
	return res;
}

/**
 * \brief           Set baudrate of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       baudrate: Pointer to the new baudrate to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_baudrate(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint8_t* baudrate) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->baudrate = *baudrate;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_BAUD);
	return res;
}

/**
 * \brief           Set primary address of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       new_primary_address: Pointer to the new primary address to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_primary_address(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint8_t* new_primary_address) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->new_primary_address = *new_primary_address;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_PRI_ADDR);
	return res;
}

/**
 * \brief           Set secondary address of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       new_secondary_address: Pointer to the new secondary address to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_secondary_address(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t* new_secondary_address) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->new_secondary_address = *new_secondary_address;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_SEC_ADDR);
	return res;
}

/**
 * \brief           Set the full identification of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       generation: Pointer to the generation ID to be set
 * \param[in]       medium: Pointer to the medium type to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_restart(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_RESTART_DEV);
	return res;
}

/** 
 * \brief           Set the power status of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       power_status: Pointer to the power status to be set (0 - off, 1 - on)
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_mbus_power_status(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, mbus_power_status_t power_status) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->mbus_power_status = power_status;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_MBUS_PWR);
	return res;
}

mbus_master_res_t nt750_set_mbus_power_status_verified(
		mbus_lib_t* mbus_master, mbus_t* nt750,
		uint32_t secondary_address, uint16_t manufacturer,
		uint32_t password, mbus_power_status_t power_status,
		mbus_power_status_t* readback_status) {
	mbus_master_res_t result;
	uint32_t previous_id;
	uint32_t previous_baudrate;
	uint8_t previous_read_type;

	if (mbus_master == NULL || nt750 == NULL || readback_status == NULL ||
		(power_status != MBUS_POWER_ON && power_status != MBUS_POWER_OFF)) {
		return MBUS_MASTER_ERR_INVALID_COMMAND;
	}
	*readback_status = MBUS_POWER_DONT_CHANGE;
	result = nt750_set_mbus_power_status(
		mbus_master, nt750, secondary_address, manufacturer, password,
		power_status);
	if (result != MBUS_MASTER_OK) {
		return result;
	}

	previous_id = mbus_master->master.mbus_id;
	previous_read_type = mbus_master->master.read_type;
	previous_baudrate = mbus_master->master.baudrate;
	mbus_master->master.mbus_id = mbus_master_dec_to_bcd(secondary_address);
	mbus_master->master.read_type = 0u;
	mbus_master->master.baudrate = 0u;
	result = mbus_master_read(mbus_master);
	if (result == MBUS_MASTER_OK) {
		result = nt750_verify_power_readback(
			&mbus_master->master.receive_buffer,
			mbus_master_dec_to_bcd(secondary_address), manufacturer,
			power_status, readback_status);
	}
	mbus_master->master.mbus_id = previous_id;
	mbus_master->master.read_type = previous_read_type;
	mbus_master->master.baudrate = previous_baudrate;
	return result;
}

/** 
 * \brief           Set the change password of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the current password
 * \param[in]       new_password: Pointer to the new password to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_change_password(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint32_t* new_password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->new_password = *new_password;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_CHNGE_PASS);
	return res;
}

/** 
 * \brief           Set the service mode status of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       service_mode_status: Pointer to the service mode status to be set (0 - off, 1 - on)
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_service_mode_status(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, mbus_service_mode_t* service_mode_status) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->service_mode_status = *service_mode_status;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_SERVICE_MODE);
	return res;
}

/** 
 * \brief           Set the calibration current of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       calibration_current_mA: Pointer to the calibration current in mA to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 * \Important Note: Before calling this function, service mode must be set to on
 */
mbus_master_res_t nt750_set_calibration_current(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint16_t* calibration_current_mA) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->calibration_current_mA = *calibration_current_mA;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_CALIBRATION_CURRENT);
	return res;
}

/** 
 * \brief           Set the lock status of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       device_lock_status: Pointer to the device lock status to be set (0 - unlock, 1 - lock)
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 * \Important Note: Before calling this function, service mode must be set to on
 */
mbus_master_res_t nt750_set_lock_device(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->device_lock_status = 1;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_LOCK_DEV);
	return res;
}

/** 
 * \brief           Set the unlock status of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       device_lock_status: Pointer to the device lock status to be set (0 - unlock, 1 - lock)
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 * \Important Note: Before calling this function, service mode must be set to on
 */
mbus_master_res_t nt750_set_unlock_device(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->device_lock_status = 0;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_UNLOCK_DEV);
	return res;
}

/** 
 * \brief           Set the customer information of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       customer_1: Pointer to the first customer location to be set
 * \param[in]       customer_2: Pointer to the second customer location to be set
 * \param[in]       customer_3: Pointer to the third customer location to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_customer(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint32_t* customer_1, uint32_t* customer_2, uint32_t* customer_3) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->customer_location_1 = *customer_1;
	nt750->customer_location_2 = *customer_2;
	nt750->customer_location_3 = *customer_3;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_CUSTOMER);
	return res;
}

/** 
 * \brief           Set the factory reset of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_factory_reset(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_FCTRY_RST);
	return res;
}

/** 
 * \brief           Set the factory reset of the NT750 except calibration via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_factory_reset_except_calibration(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_FCTRY_RST_EXC_CAL);
	return res;
}

/** 
 * \brief           Set the recovery period of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       recovery_periode: Pointer to the recovery period in seconds to be set
 * \param[in]       fast_recovery_periode: Pointer to the fast recovery period in seconds to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_recovery_periode(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint32_t* recovery_periode, uint32_t* fast_recovery_periode) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->recovery_periode = *recovery_periode;
	nt750->fast_recovery_periode = *fast_recovery_periode;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_RECOVERY_PERIODE);
	return res;
}

/** 
 * \brief           Set the recovery try count of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       recovery_try_count: Pointer to the recovery try count to be set
 * \param[in]       fast_recovery_try_count: Pointer to the fast recovery try count to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_recovery_try_count(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint32_t* recovery_try_count, uint32_t* fast_recovery_try_count) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->recovery_try_count = *recovery_try_count;
	nt750->fast_recovery_try_count = *fast_recovery_try_count;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_RECOVERY_TRY_COUNT);
	return res;
}

/** 
 * \brief           Set the over current limit of the NT750 via secondary address mode
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       over_current_limit: Pointer to the over current limit in mA to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_over_current_limit(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint32_t* over_current_limit) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->over_current_limit = *over_current_limit;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_OVERCURR_LIM);
	return res;
}

/** 
 * \brief           Set the breaking current limit of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       breaking_current_limit: Pointer to the breaking current limit in mA to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_breaking_current_limit(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint32_t* breaking_current_limit) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->breaking_current_limit = *breaking_current_limit;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_BREAKCURR_LIM);
	return res;
}

/** 
 * \brief           Set the reset calibration of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_reset_calibration(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_RESET_CALIBRATION);
	return res;
}

/** 
 * \brief           Set the breaking current compare match count of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       breaking_current_compare_match_count: Pointer to the breaking current compare match count to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_breaking_current_compare_match_count(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, uint8_t* breaking_current_compare_match_count) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->breaking_current_compare_match_count = *breaking_current_compare_match_count;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_BREAKCURR_COMPARE_MATCH_CNT);
	return res;
}

/** 
 * \brief           Set the mbus receiving current treshold of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 * \param[in]       mbus_receiving_current_treshold: Pointer to the mbus receiving current treshold in mA to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_mbus_receive_current_treshold(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password, float* f_mbus_receiving_current_treshold) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	nt750->f_mbus_receiving_current_treshold = *f_mbus_receiving_current_treshold;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_MBUS_RECEIVECURR_TRESHOLD);
	return res;
}

/** 
 * \brief           Set the clean all fault records of the NT750 via secondary address mode
 * \param[in,out]   mbus_master: Pointer to mbus_master simple structure
 * \param[in,out]   nt750: Pointer to nt750 structure
 * \param[in]       secondary_address: Pointer to the current secondary address
 * \param[in]       manufacturer: Pointer to the manufacturer ID to be set
 * \param[in]       password: Pointer to the password to be set
 *
 * \return          mbus_master_res_t type indicating the result of the operation
 * \Important Note: After calling this function, NT750's raw response stored in mbus_master.raw_data
 */
mbus_master_res_t nt750_set_clean_all_fault_records(mbus_lib_t* mbus_master, mbus_t* nt750, uint32_t secondary_address, uint16_t manufacturer, uint32_t password) {
	mbus_master_res_t res = MBUS_MASTER_ERR;
	nt750->secondary_address = secondary_address;
	nt750->manufacturer = manufacturer;
	nt750->password = password;
	res = mbus_master_set(mbus_master, nt750, NT750_SET_CLEAN_ALL_FAULT_RECORDS);
	return res;
}

#endif /* MBUS_MASTER_CFG_NT750_ENABLED */

