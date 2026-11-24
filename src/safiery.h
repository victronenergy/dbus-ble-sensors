#ifndef SAFIERY_H
#define SAFIERY_H

#include <stdint.h>
#include <bluetooth/bluetooth.h>

#include "ble-handler.h"

int safiery_handle_mfg(const ble_packet_t *packet);

#endif
