// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2019 Gwenhael Goavec-Merou <gwenhael.goavec-merou@trabucayre.com>
 */

#ifndef SRC_SPIFLASH_HPP_
#define SRC_SPIFLASH_HPP_

#include <map>
#include <string>

#include "flashInterface.hpp"
#include "spiFlashdb.hpp"

/* Flash memory section record
 * one instance per section when the bitstream contains gap
 */
class FlashDataSection {
	public:
		explicit FlashDataSection(uint32_t start_addr):_start_addr(start_addr) {}

		/* append data set to existing */
		void append(const uint8_t *data, size_t length) {
			if (data && length > 0)
				_record.insert(_record.end(), data, data + length);
		}
		/* Return section start addr */
		uint32_t getStartAddr() const noexcept { return _start_addr; }
		/* Return last data addr */
		uint32_t getCurrentAddr() const noexcept { return _start_addr + static_cast<uint32_t>(_record.size()); }
		/* Return section length */
		size_t getLength() const noexcept { return _record.size(); }
		/* Return section data set */
		const std::vector<uint8_t> &getRecord() const noexcept { return _record; }

	private:
		uint32_t _start_addr; // Section Start Address
		std::vector<uint8_t> _record; // Data set
};

class SPIFlash {
	public:
		SPIFlash(FlashInterface *spi, bool unprotect, int8_t verbose);
		virtual ~SPIFlash() {}

		/* power */
		virtual void power_up();
		virtual void power_down();
		virtual void reset();
		/* protection */
		int write_enable();
		int write_disable();
		/*!
		 * \brief disable protection for all sectors
		 * \return -1 if write enable or disabling failed
		 */
		int disable_protection();
		/*!
		 * \brief enable protection for selected blocks
		 * \param[in] protect_code: bp + tb combination
		 * \return -1 if write enable or enabling failed
		 */
		int enable_protection(uint8_t protect_code = 0x1c);
		/*!
		 * \brief enable protection for specified area
		 * \param[in] length: TODO
		 * \return -1 if write enable or enabling failed
		 */
		int enable_protection(uint32_t len);
		/*!
		 * \brief unlock all sectors: specific to
		 * Microchip SST26VF032B / SST26VF032BA
		 * \return false if unlock fail
		 */
		bool global_unlock();
		/*!
		 * \brief bulk_erase: full Flash erase
		 * \param[in] verbose: display message for each steps
		 * \param[in] skip_bp_check: check if the flash is protected
		 *            before erase, re-apply protect after.
		 * \return 0 for success, -1 otherwise
		 */
		int bulk_erase(bool verbose=false, bool skip_bp_check=false);
		/*!
		 * \brief erase one sector (4Kb)
		 */
		int sector_erase(int addr);
		/*!
		 * \brief erase one 32Kb block
		 */
		int block32_erase(int addr);
		/*!
		 * \brief erase one 64Kb block
		 */
		int block64_erase(int addr);
		/*!
		 * \brief erase n sectors starting at base_addr
		 */
		int sectors_erase(int base_addr, int len);
		/* write */
		int write_page(int addr, const uint8_t *data, int len);
		/* read */
		int read(int base_addr, uint8_t *data, int len);
		/*!
		 * \brief read len Byte starting at base_addr and store
		 *        into filename
		 * \param[in] filename: file name
		 * \param[in] base_addr: starting address in flash memory
		 * \param[in] len: length (in Byte)
		 * \param[in] rd_burst: size of packet to read
		 * \return false if read fails or filename can't be open, true otherwise
		 */
		bool dump(const std::string &filename, const int &base_addr,
				const int &len, int rd_burst = 0);
		/* combo flash + erase */
		bool erase_and_prog(const std::vector<FlashDataSection> &sections, bool full_erase=false);
		int erase_and_prog(int base_addr, const uint8_t *data, int len);
		/*!
		 * \brief check if area base_addr to base_addr + len match
		 *        data content
		 * \param[in] base_addr: base address to read
		 * \param[in] data: theoretical area content
		 * \param[in] len: length (in Byte) to area and data
		 * \param[in] rd_burst: size of packet to read
		 * \return false if read fails or content didn't match, true otherwise
		 */
		bool verify(const int &base_addr, const uint8_t *data,
				const int &len, int rd_burst = 0);
		/* return status register value */
		uint8_t read_status_reg();
		/* display/info */
		void display_status_reg(uint8_t reg);
		void display_status_reg() {display_status_reg(read_status_reg());}
		virtual void read_id();
		uint16_t readNonVolatileCfgReg();
		uint16_t readVolatileCfgReg();
		bool set_quad_bit(bool set_quad);

		bool enter_4Byte_addr_mode();
		bool exit_4Byte_addr_mode();

		/*!
		 * \brief return current JEDEC ID value
		 * \return JEDEC ID read by read_id()
		 */
		uint32_t get_jedec_id() const noexcept { return _jedec_id; }

		/*!
		 * \brief read one Security Register
		 * \param[in] id: security register index
		 * \param[out] buffer: destination buffer
		 * \param[in] len: number of byte to read (max 256)
		 * \return false on invalid parameter, unknown index or SPI transfer
		 *         failure, true otherwise
		 */
		bool read_security_register(uint8_t id, uint8_t *buffer,
				uint32_t len = 256);

	protected:
		/*!
		 * \brief retrieve TB (Top/Bottom) bit from one register
		 *        (depends on flash)
		 * \return -1 if unknown register, 1 or 0 otherwise
		 */
		int8_t get_tb();

		/*!
		 * \brief retrieve BP (Block protect) bit from status register
		 * \return BP
		 */
		uint8_t get_bp();

		/* \brief convert bp_offset (see spiFlashdb) to a mask
		 * \return bitmask (0x1c (default) for unknown device)
		 *         or based on bp_offset (see spiFlashdb)
		 */
		uint8_t get_bp_mask();

	private:
		bool prepare_flash(const int base_addr, const int len);

	public:
		/*!
		 * \brief convert block protect to len in byte
		 * \param[in] bp: block protection
		 * \return protect area in byte
		 */
		std::map<std::string, uint32_t> bp_to_len(uint8_t bp, uint8_t tb);

	protected:
		/*!
		 * \brief convert len (in byte) to corresponding block protect
		 * \param[in] len: len in byte
		 * \return bp code (based on chip bp[x] position)
		 */
		uint8_t len_to_bp(uint32_t len);

		FlashInterface *_spi;
		int8_t _verbose;
		uint32_t _jedec_id; /**< CHIP ID */
		flash_t *_flash_model; /**< detect flash model */
		bool _unprotect; /**< allows to unprotect memory before write */
		bool _must_relock;
		uint8_t _status;
		bool _addr_4b_mode; /**< 4-byte address mode: 4-byte address for all instructions */
};

#endif  // SRC_SPIFLASH_HPP_
