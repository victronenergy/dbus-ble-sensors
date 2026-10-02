#ifndef BLE_HANDLER_H
#define BLE_HANDLER_H

#include <stdbool.h>
#include <stdint.h>
#include <bluetooth/bluetooth.h>

#define MFG_ID_GOBIUS	0x0F53
#define MFG_ID_NORDIC	0x0059
#define MFG_ID_RUUVI	0x0499
#define MFG_ID_SAFIERY	0x0067
#define MFG_ID_SENSO4S	0x09CC
#define MFG_ID_VICTRON	0x02E1
#define MFG_ID_GARNET	0x0CC0

enum data_source {
	DATA_SOURCE_BLE,
	DATA_SOURCE_GATEWAY,

	DATA_SOURCE_NONE,
};

/* Data is borrowed: raw AD structures during parsing, manufacturer payload during dispatch. */
typedef struct ble_packet {
	bdaddr_t addr;
	enum data_source source;
	bool has_source_addr;
	bdaddr_t source_addr;
	bool has_rssi;
	int8_t rssi;
	uint16_t mfg_id;
	const uint8_t *data;
	int len;
} ble_packet_t;

int ble_handle_mfg(const ble_packet_t *packet);
void ble_handle_name(const ble_packet_t *packet, const uint8_t *buf, int len);
int ble_parse_adv(const ble_packet_t *packet);

#endif
