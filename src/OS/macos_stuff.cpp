// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Gwenhael Goavec-Merou <gwenhael.goavec-merou@trabucayre.com>
 */

#include "macos_stuff.hpp"

#include <limits.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOBSD.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/serial/IOSerialKeys.h>

#include <string>
#include <utility>
#include <vector>

#include "libusb_ll.hpp"

/* A serial port has two device nodes: callout (/dev/cu.*) and
 * dial-in (/dev/tty.*). dev.path is the callout one (or dial-in when
 * no callout), both are accepted by get_infos_from_tty().
 */
struct macos_tty {
	std::string callout;  /* cu.xxx */
	std::string dialin;   /* tty.xxx */
	cable_details_t dev;
};

/* "none" when absent (same as libusb_ll) */
static std::string or_none(const std::string &val)
{
	return val.empty() ? "none" : val;
}

static std::string node_name(const std::string &path)
{
	const size_t pos = path.find_last_of('/');
	return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

static bool cf_number_to_u32(CFTypeRef value, uint32_t &out)
{
	if (value == nullptr || CFGetTypeID(value) != CFNumberGetTypeID())
		return false;
	return CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberSInt32Type, &out);
}

static bool cf_property_u32(io_registry_entry_t service, CFStringRef key,
	uint32_t &out)
{
	CFTypeRef value = IORegistryEntryCreateCFProperty(service, key,
		kCFAllocatorDefault, 0);
	bool ret = cf_number_to_u32(value, out);
	if (value != nullptr)
		CFRelease(value);
	return ret;
}

static std::string cf_property_string(io_registry_entry_t service,
	CFStringRef key)
{
	CFTypeRef value = IORegistryEntryCreateCFProperty(service, key,
		kCFAllocatorDefault, 0);
	if (value == nullptr)
		return "";

	std::string ret;
	if (CFGetTypeID(value) == CFStringGetTypeID()) {
		char buffer[PATH_MAX];
		if (CFStringGetCString(static_cast<CFStringRef>(value), buffer,
				sizeof(buffer), kCFStringEncodingUTF8))
			ret = buffer;
	}
	CFRelease(value);
	return ret;
}

/* Walk up the IOService plane until reaching the USB device.
 * On success usb_dev is retained: caller must release it.
 */
static bool find_usb_parent(io_registry_entry_t service,
	io_registry_entry_t &usb_dev)
{
	io_registry_entry_t current = service;
	IOObjectRetain(current);

	while (current != IO_OBJECT_NULL) {
		if (IOObjectConformsTo(current, "IOUSBHostDevice") ||
				IOObjectConformsTo(current, "IOUSBDevice")) {
			usb_dev = current;
			return true;
		}

		io_registry_entry_t parent = IO_OBJECT_NULL;
		kern_return_t kr = IORegistryEntryGetParentEntry(current,
			kIOServicePlane, &parent);
		IOObjectRelease(current);
		if (kr != KERN_SUCCESS)
			break;
		current = parent;
	}

	return false;
}

/* Fill tty from a serial (IOSerialBSDClient) service.
 * Returns false when the service is not backed by a USB device.
 */
static bool tty_from_service(io_registry_entry_t serial_service,
	macos_tty &tty)
{
	tty.callout = node_name(cf_property_string(serial_service,
		CFSTR(kIOCalloutDeviceKey)));
	tty.dialin = node_name(cf_property_string(serial_service,
		CFSTR(kIODialinDeviceKey)));
	if (tty.callout.empty() && tty.dialin.empty())
		return false;

	io_registry_entry_t usb_dev = IO_OBJECT_NULL;
	if (!find_usb_parent(serial_service, usb_dev))
		return false;

	cable_details_t &dev = tty.dev;
	dev.path = "/dev/" + (tty.callout.empty() ? tty.dialin : tty.callout);

	uint32_t value = 0;
	if (cf_property_u32(usb_dev, CFSTR("idVendor"), value))
		dev.vid = static_cast<uint16_t>(value);
	if (cf_property_u32(usb_dev, CFSTR("idProduct"), value))
		dev.pid = static_cast<uint16_t>(value);
	if (cf_property_u32(usb_dev, CFSTR("USB Address"), value))
		dev.device = static_cast<uint8_t>(value);
	/* same bus number as libusb (darwin backend): locationID[31:24] */
	if (cf_property_u32(usb_dev, CFSTR("locationID"), value))
		dev.bus = static_cast<uint8_t>((value >> 24) & 0xff);
	dev.serial = or_none(cf_property_string(usb_dev,
		CFSTR("USB Serial Number")));
	dev.manufacturer = or_none(cf_property_string(usb_dev,
		CFSTR("USB Vendor Name")));
	dev.product = or_none(cf_property_string(usb_dev,
		CFSTR("USB Product Name")));

	IOObjectRelease(usb_dev);
	return dev.vid != 0 && dev.pid != 0;
}

/* Scan IOKit serial services backed by a USB device */
static std::vector<macos_tty> list_macos_ttys()
{
	std::vector<macos_tty> ttys;
	CFMutableDictionaryRef matching = IOServiceMatching(kIOSerialBSDServiceValue);
	if (matching == nullptr)
		return ttys;
	CFDictionarySetValue(matching, CFSTR(kIOSerialBSDTypeKey),
		CFSTR(kIOSerialBSDAllTypes));

	io_iterator_t iterator = IO_OBJECT_NULL;
	kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault,
		matching, &iterator);
	if (kr != KERN_SUCCESS)
		return ttys;

	io_object_t service;
	while ((service = IOIteratorNext(iterator)) != IO_OBJECT_NULL) {
		macos_tty tty;
		if (tty_from_service(service, tty))
			ttys.push_back(std::move(tty));
		IOObjectRelease(service);
	}
	IOObjectRelease(iterator);
	return ttys;
}

bool get_infos_from_tty(const std::string &ttyname, cable_details_t &dev)
{
	/* Accepts /dev/xxx or xxx, callout or dial-in */
	const std::string name = node_name(ttyname);
	if (name.empty())
		return false;

	for (macos_tty &tty : list_macos_ttys()) {
		if (tty.callout != name && tty.dialin != name)
			continue;
		dev = std::move(tty.dev);
		dev.path = "/dev/" + name;
		return true;
	}
	return false;
}

std::vector<cable_details_t> list_usb_ttys()
{
	std::vector<cable_details_t> ttys;
	for (macos_tty &tty : list_macos_ttys())
		ttys.push_back(std::move(tty.dev));
	return ttys;
}
