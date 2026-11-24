#ifndef VICTRON_H
#define VICTRON_H


#include <stdint.h>
#include <bluetooth/bluetooth.h>

#include "ble-dbus.h"
#include "ble-handler.h"

struct victron_device {
	const struct dev_info *dev_info;
	const char *def_name;
};

int victron_handle_mfg(const ble_packet_t *packet);

#endif
