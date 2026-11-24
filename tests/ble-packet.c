/* Run with: cc -ffunction-sections -fdata-sections -Isrc -Iext/velib/inc $(pkg-config --cflags dbus-1) tests/ble-packet.c -Wl,--gc-sections -lbluetooth $(pkg-config --libs dbus-1) -o /tmp/ble-packet-test && /tmp/ble-packet-test */
#include <assert.h>
#include <string.h>

#include "../src/ble-handler.c"
#include "../src/ble-socket.c"
#include "../src/ble-scan.c"

static ble_packet_t received[4];
static uint8_t payloads[4][128];
static int received_count;
static char received_name[256];

static int capture(const ble_packet_t *packet)
{
	assert(received_count < 4);
	assert(packet->len <= sizeof(payloads[0]));
	received[received_count] = *packet;
	memcpy(payloads[received_count], packet->data, packet->len);
	received[received_count].data = payloads[received_count];
	received_count++;
	return 0;
}

int gobius_handle_mfg(const ble_packet_t *packet) { return capture(packet); }
int ruuvi_handle_mfg(const ble_packet_t *packet) { return capture(packet); }
int mopeka_handle_mfg(const ble_packet_t *packet) { return capture(packet); }
int safiery_handle_mfg(const ble_packet_t *packet) { return capture(packet); }
int victron_handle_mfg(const ble_packet_t *packet) { return capture(packet); }
int garnet_handle_mfg(const ble_packet_t *packet) { return capture(packet); }

struct VeItem *ble_dbus_get_dev(const char *dev)
{
	(void)dev;
	return (struct VeItem *)received;
}

int ble_dbus_set_name(struct VeItem *root, const char *name, enum name_source source)
{
	(void)root;
	assert(source == NAME_ORIG_BLE);
	snprintf(received_name, sizeof(received_name), "%s", name);
	return 0;
}

static void reset_capture(void)
{
	received_count = 0;
	received_name[0] = '\0';
}

static void check_packet(const ble_packet_t *packet, enum data_source source,
			 const uint8_t *addr, const uint8_t *source_addr, int rssi)
{
	assert(packet->source == source);
	assert(!memcmp(&packet->addr, addr, 6));
	assert(packet->has_source_addr == (source_addr != NULL));
	if (source_addr)
		assert(!memcmp(&packet->source_addr, source_addr, 6));
	assert(packet->has_rssi == (rssi != 127));
	if (packet->has_rssi)
		assert(packet->rssi == rssi);
	assert(packet->mfg_id == MFG_ID_RUUVI);
	assert(packet->len == 2);
	assert(packet->data[0] == 0x12 && packet->data[1] == 0x34);
}

static void test_gateway_v1(void)
{
	uint8_t msg[] = {
		1, BLE_SOCKET_FLAG_RSSI | BLE_SOCKET_FLAG_BRIDGE | BLE_SOCKET_FLAG_NAME,
		1, 2, 3, 4, 5, 6, 0x99, 0x04, 2, 0x12, 0x34,
		(uint8_t)-42, 7, 8, 9, 10, 11, 12, 3, 't', 'a', 'g',
	};

	reset_capture();
	ble_socket_parse(msg, sizeof(msg));
	assert(received_count == 1);
	check_packet(&received[0], DATA_SOURCE_GATEWAY, msg + 2, msg + 14, -42);
	assert(!strcmp(received_name, "tag"));

	reset_capture();
	ble_socket_parse(msg, 19);
	assert(received_count == 0);

	reset_capture();
	ble_socket_parse(msg, 22);
	assert(received_count == 1);
	assert(received_name[0] == '\0');

	msg[1] = 0;
	reset_capture();
	ble_socket_parse(msg, 13);
	assert(received_count == 1);
	check_packet(&received[0], DATA_SOURCE_GATEWAY, msg + 2, NULL, 127);

	msg[1] = BLE_SOCKET_FLAG_RSSI;
	msg[13] = 0x7f;
	reset_capture();
	ble_socket_parse(msg, 14);
	assert(received_count == 1);
	assert(received[0].has_rssi && received[0].rssi == 127);
}

static void test_gateway_v2(void)
{
	uint8_t msg[] = {
		2, 7, 8, 9, 10, 11, 12, 1, 2, 3, 4, 5, 6, (uint8_t)-63,
		5, 0xff, 0x99, 0x04, 0x12, 0x34,
		4, 0x09, 't', 'a', 'g',
		5, 0xff, 0x99, 0x04, 0x12, 0x34,
	};

	reset_capture();
	ble_socket_parse(msg, sizeof(msg));
	assert(received_count == 2);
	check_packet(&received[0], DATA_SOURCE_GATEWAY, msg + 7, msg + 1, -63);
	check_packet(&received[1], DATA_SOURCE_GATEWAY, msg + 7, msg + 1, -63);
	assert(!strcmp(received_name, "tag"));

	msg[13] = 0x7f;
	reset_capture();
	ble_socket_parse(msg, 20);
	assert(received_count == 1);
	check_packet(&received[0], DATA_SOURCE_GATEWAY, msg + 7, msg + 1, 127);

	reset_capture();
	ble_socket_parse(msg, 19);
	assert(received_count == 0);
}

static void test_local_scan(void)
{
	uint8_t legacy[LE_ADVERTISING_INFO_SIZE + 7] = { 0 };
	uint8_t extended[sizeof(le_ext_advertising_info) + 6] = { 0 };
	le_advertising_info *adv = (le_advertising_info *)legacy;
	le_ext_advertising_info *ext = (le_ext_advertising_info *)extended;
	const uint8_t addr[] = { 1, 2, 3, 4, 5, 6 };
	const uint8_t data[] = { 5, 0xff, 0x99, 0x04, 0x12, 0x34 };

	memcpy(&adv->bdaddr, addr, 6);
	adv->length = sizeof(data);
	memcpy(adv->data, data, sizeof(data));
	adv->data[sizeof(data)] = (uint8_t)-55;
	reset_capture();
	ble_scan_parse_adv(legacy, sizeof(legacy), 1);
	assert(received_count == 1);
	check_packet(&received[0], DATA_SOURCE_BLE, addr, NULL, -55);
	reset_capture();
	ble_scan_parse_adv(legacy, sizeof(legacy) - 1, 1);
	assert(received_count == 0);

	memcpy(&ext->bdaddr, addr, 6);
	ext->length = sizeof(data);
	ext->rssi = 0x7f;
	memcpy(ext->data, data, sizeof(data));
	reset_capture();
	ble_scan_parse_ext_adv(extended, sizeof(extended), 1);
	assert(received_count == 1);
	check_packet(&received[0], DATA_SOURCE_BLE, addr, NULL, 127);
	reset_capture();
	ble_scan_parse_ext_adv(extended, sizeof(extended) - 1, 1);
	assert(received_count == 0);
}

int main(void)
{
	test_gateway_v1();
	test_gateway_v2();
	test_local_scan();
	return 0;
}
