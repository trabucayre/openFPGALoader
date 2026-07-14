// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Gwenhael Goavec-Merou <gwenhael.goavec-merou@trabucayre.com>
 */

#include "linux_stuff.hpp"

#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

#include "libusb_ll.hpp"

namespace fs = std::filesystem;

/* Read a sysfs attribute into buf (NUL terminated, trailing '\n' removed).
 * Returns the string length, or -1 when the file can't be read or is empty.
 */
static ssize_t read_attr(const fs::path &path, char *buf, size_t size)
{
	const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -1;
	ssize_t len = read(fd, buf, size - 1);
	close(fd);
	if (len <= 0)
		return -1;
	if (buf[len - 1] == '\n')
		len--;
	buf[len] = '\0';
	return len;
}

/* Read a 32-bit unsigned value written in base (10 or 16, without 0x
 * prefix) from a sysfs attribute. The whole content must be a valid number.
 */
static bool read_uint32(const fs::path &path, int base, uint32_t &val)
{
	char buf[32];
	if (read_attr(path, buf, sizeof(buf)) <= 0)
		return false;
	/* strtoul accepts leading spaces and '-': refuse them */
	if (!isxdigit(static_cast<unsigned char>(buf[0])))
		return false;
	char *end;
	errno = 0;
	const unsigned long tmp = strtoul(buf, &end, base);
	if (errno != 0 || *end != '\0' || tmp > UINT32_MAX)
		return false;
	val = static_cast<uint32_t>(tmp);
	return true;
}

/* Read a 16-bit hexadecimal value (idVendor, idProduct) */
static bool read_hex(const fs::path &path, uint16_t &val)
{
	uint32_t tmp;
	if (!read_uint32(path, 16, tmp) || tmp > UINT16_MAX)
		return false;
	val = static_cast<uint16_t>(tmp);
	return true;
}

/* Read a string attribute (serial, ...). A USB string descriptor is at
 * most 126 UTF-16 chars, so at most 378 bytes in UTF-8.
 */
static bool read_string(const fs::path &path, std::string &val)
{
	char buf[512];
	const ssize_t len = read_attr(path, buf, sizeof(buf));
	if (len < 0)
		return false;
	val.assign(buf, len);
	return true;
}

/* Read a string attribute, "none" when absent (same as libusb_ll) */
static std::string read_string_or_none(const fs::path &path)
{
	std::string val;
	if (!read_string(path, val) || val.empty())
		return "none";
	return val;
}

/* Walk up from the tty's device directory until reaching the USB device
 * directory (the one with busnum/devnum attributes) and read its
 * busnum, devnum, idVendor, idProduct, serial, manufacturer and product
 * (optional). This works whatever the driver layout:
 *  - usb-serial: .../1-2.4:1.0/ttyUSB0  -> interface -> device
 *  - cdc_acm:    .../1-2.4:1.0          -> device
 * and whatever the hub depth.
 * Returns false when the tty is not backed by a USB device.
 */
static bool find_usb_parent(fs::path p, cable_details_t &dev)
{
	const fs::path stop("/sys/devices");
	while (!p.empty() && p != stop && p != p.root_path()) {
		uint32_t busnum, devnum;
		// If busnum: here are at the USB device level
		if (read_uint32(p / "busnum", 10, busnum)) {
			/* devnum must be here too: don't go up to the hub */
			if (!read_uint32(p / "devnum", 10, devnum))
				return false;
			/* libusb (and USB) bus/device numbers are 8 bits */
			if (busnum > UINT8_MAX || devnum > UINT8_MAX)
				return false;
			dev.bus = static_cast<uint8_t>(busnum);
			dev.device = static_cast<uint8_t>(devnum);
			if (!read_hex(p / "idVendor", dev.vid))
				dev.vid = 0;
			if (!read_hex(p / "idProduct", dev.pid))
				dev.pid = 0;
			dev.serial = read_string_or_none(p / "serial");
			dev.manufacturer = read_string_or_none(p / "manufacturer");
			dev.product = read_string_or_none(p / "product");
			return true;
		}
		p = p.parent_path();
	}
	return false;
}

bool get_infos_from_tty(const std::string &ttyname, cable_details_t &dev)
{
	std::error_code ec;

	/* Accepts /dev/ttyXXX or ttyXXX */
	const std::string name = fs::path(ttyname).filename().string();
	fs::path path("/sys/class/tty/" + name);

	// device directory only exists for ttySxx and ttyUSBx/ttyACMx
	// when absent => error.
	// This path is used at a starting point because it short the journey.
	const fs::path sys_dev = fs::canonical(path / "device", ec);
	if (ec) // Nothing here tty[0-9]*
		return false;

	if (!find_usb_parent(sys_dev, dev))
		return false;
	dev.path = "/dev/" + name;

	return true;
}

std::vector<cable_details_t> list_usb_ttys()
{
	std::vector<cable_details_t> ttys;
	std::error_code ec;

	fs::directory_iterator it("/sys/class/tty", ec), end;
	for (; !ec && it != end; it.increment(ec)) {
		cable_details_t dev;
		if (!get_infos_from_tty(it->path().string(), dev))
			continue;
		ttys.push_back(std::move(dev));
	}
	return ttys;
}
