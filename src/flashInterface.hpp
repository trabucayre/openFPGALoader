// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2020 Gwenhael Goavec-Merou <gwenhael.goavec-merou@trabucayre.com>
 */

#ifndef SRC_FLASHINTERFACE_HPP_
#define SRC_FLASHINTERFACE_HPP_

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

/*!
 * \file FlashInterface.hpp
 * \class FlashInterface
 * \brief abstract class between spi implementation and converters
 * \author Gwenhael Goavec-Merou
 */

class FlashDataSection;

class FlashInterface {
 public:
	FlashInterface();
	FlashInterface(const std::string &filename, int8_t verbose,
			uint32_t rd_burst, bool verify, bool skip_load_bridge = false,
			bool skip_reset = false);
	virtual ~FlashInterface() {}

	bool detect_flash();
	bool protect_flash(uint32_t len);
	bool unprotect_flash();
	bool set_quad_bit(bool set_quad);
	bool bulk_erase_flash();
	void set_filename(const std::string &filename) {_spif_filename = filename;}

	/*!
	 * \brief write len byte into flash starting at offset,
	 *        optionally verify after write and unprotect
	 *        blocks if required and allowed
	 * \param[in] offset: offset into flash
	 * \param[in] data: data to write
	 * \param[in] len: byte len to write
	 * \param[in] verify: verify flash after write
	 * \param[in] unprotect_flash: unprotect blocks if allowed and required
	 * \param[in] rd_burst: read flash by rd_burst bytes
	 * \param[in] verbose: verbose level
	 * \return false when something fails
	 */
	bool write(uint32_t offset, const uint8_t *data, uint32_t len,
		bool unprotect_flash);

	bool write(const std::vector<FlashDataSection>&sections,
		bool unprotect_flash, bool full_erase=false);

	/*!
	 * \brief read flash offset byte starting at base_addr and
	 *        store into data buffer
	 * \param[in] data: buffer where to store
	 * \param[in] base_addr: offset into flash
	 * \param[in] len: byte len to read
	 * \return false when something fails
	 */
	bool read(uint8_t *data, uint32_t base_addr, uint32_t len);

	/*!
	 * \brief read flash offset byte starting at base_addr and
	 *        store into filename
	 * \param[in] filename: file to store
	 * \param[in] base_addr: offset into flash
	 * \param[in] len: byte len to read
	 * \param[in] rd_burst: read flash by rd_burst bytes
	 * \param[in] verbose: verbose level
	 * \return false when something fails
	 */
	bool dump(uint32_t base_addr, uint32_t len);

	/*!
	 * \brief send a command, followed by len byte.
	 * \param[in] cmd: command/opcode to send
	 * \param[in] tx: buffer to send
	 * \param[in] rx: buffer for read access
	 * \param[in] len: number of byte to send/receive (cmd not comprise)
	 *                 to send only a cmd set len to 0
	 * \return 0 when success
	 */
	virtual int spi_put(uint8_t cmd, const uint8_t *tx, uint8_t *rx,
						uint32_t len) = 0;

	/*!
	 * \brief send a command with distinct write/read lengths.
	 * \param[in] cmd: command/opcode to send
	 * \param[in] tx: buffer to send
	 * \param[in] tx_len: number of byte to send (cmd not comprise)
	 * \param[out] rx: buffer for read access
	 * \param[in] rx_len: number of byte to read
	 * \return 0 when success
	 */
	virtual int spi_put(uint8_t cmd, const uint8_t *tx, const uint32_t tx_len,
		uint8_t *rx, const uint32_t rx_len);

	/*!
	 * \brief send a command, followed by len byte.
	 * \param[in] tx: buffer to send
	 * \param[in] rx: buffer for read access
	 * \param[in] len: number of byte to send/receive
	 * \return 0 when success
	 */
	virtual int spi_put(const uint8_t *tx, uint8_t *rx, uint32_t len);

	/*!
	 * \brief wait until register content and mask match cond, or timeout
	 * \param[in] cmd: register to read
	 * \param[in] mask: mask used with read byte
	 * \param[in] cond: condition to wait
	 * \param[in] timeout: number of try before fail
	 * \return 0 when success, -ETIME when timeout occur
	 */
	virtual int spi_wait(uint8_t cmd, uint8_t mask, uint8_t cond,
			uint32_t timeout, bool verbose = false) = 0;

 protected:
	/*!
	 * \brief prepare SPI flash access
	 */
	virtual bool prepare_flash_access() {return false;}
	/*!
	 * \brief restore frequency after flash ID read
	 */
	virtual void restore_flash_access_frequency() {}
	/*!
	 * \brief end of SPI flash access
	 */
	virtual bool post_flash_access() {return false;}

	int8_t _spif_verbose;
	uint32_t _spif_rd_burst;
	bool _spif_verify;
	bool _skip_load_bridge;
	bool _skip_reset; /*!< don't reset the device after write */

 private:
	std::string _spif_filename;

 protected:
	/*!
	 * \brief compares spi_xx_buf size with parameters, growth capacity
	 *    when buffers are too small
	 * \param[in] size: requested min size
	 */
	void resize_spi_buffers(size_t size);

	std::vector<uint8_t> _spi_rx_buf;  /*!< buffer used for spi_put rx */
	std::vector<uint8_t> _spi_tx_buf;  /*!< buffer used for spi_put tx */
};
#endif  // SRC_FLASHINTERFACE_HPP_
