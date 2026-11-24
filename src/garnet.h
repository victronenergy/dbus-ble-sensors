#ifndef GARNET_H
#define GARNET_H

#include <stdint.h>
#include <bluetooth/bluetooth.h>

#include "ble-handler.h"

int garnet_handle_mfg(const ble_packet_t *packet);

#endif // GARNET_H
