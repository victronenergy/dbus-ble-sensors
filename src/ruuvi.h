#ifndef RUUVI_H
#define RUUVI_H

#include <stdint.h>
#include <bluetooth/bluetooth.h>

#include "ble-handler.h"

int ruuvi_handle_mfg(const ble_packet_t *packet);

#endif
