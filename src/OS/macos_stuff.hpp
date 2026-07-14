// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Gwenhael Goavec-Merou <gwenhael.goavec-merou@trabucayre.com>
 */

#ifndef SRC_MACOS_STUFF_HPP_
#define SRC_MACOS_STUFF_HPP_

#include <string>
#include <vector>

struct cable_details_t;

/* Fill dev (bus, device, vid, pid, serial, manufacturer, product and path)
 * with the USB informations of a tty.
 * ttyname: "/dev/cu.XXX", "/dev/tty.XXX", "cu.XXX" or "tty.XXX"
 * Returns false when the tty doesn't exist or is not backed by a USB device.
 */
bool get_infos_from_tty(const std::string &ttyname, cable_details_t &dev);

/* Scan IOKit serial services once and return all ttys backed by a USB
 * device (path: callout node /dev/cu.XXX)
 */
std::vector<cable_details_t> list_usb_ttys();

#endif  // SRC_MACOS_STUFF_HPP_
