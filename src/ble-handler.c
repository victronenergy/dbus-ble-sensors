#include "ble-handler.h"
#include "ble-dbus.h"
#include "garnet.h"
#include "gobius.h"
#include "mopeka.h"
#include "ruuvi.h"
#include "safiery.h"
#include "senso4s.h"
#include "victron.h"

struct mfg_data_handler {
	uint16_t id;
	int (*handler)(const ble_packet_t *packet);
};

static const struct mfg_data_handler mfg_data_handlers[] = {
	{ MFG_ID_GOBIUS,	gobius_handle_mfg },
	{ MFG_ID_RUUVI,		ruuvi_handle_mfg },
	{ MFG_ID_NORDIC,	mopeka_handle_mfg },
	{ MFG_ID_SAFIERY,	safiery_handle_mfg },
	{ MFG_ID_NORDIC,	senso4s_handle_mfg },
	{ MFG_ID_SENSO4S,	senso4s_handle_mfg },
	{ MFG_ID_VICTRON,	victron_handle_mfg },
	{ MFG_ID_GARNET,	garnet_handle_mfg },
};

void ble_handle_name(const ble_packet_t *packet, const uint8_t *buf, int len)
{
	const bdaddr_t *bdaddr = &packet->addr;
	struct VeItem *droot;
	char name[256];
	char dev[16];

	snprintf(dev, sizeof(dev), "%02x%02x%02x%02x%02x%02x", bdaddr->b[5], bdaddr->b[4], bdaddr->b[3],
		 bdaddr->b[2], bdaddr->b[1], bdaddr->b[0]);

	droot = ble_dbus_get_dev(dev);
	if (!droot)
		return;

	if (len >= sizeof(name))
		len = sizeof(name) - 1;

	memcpy(name, buf, len);
	name[len] = 0;
	ble_dbus_set_name(droot, name, NAME_ORIG_BLE);
}

int ble_handle_mfg(const ble_packet_t *packet)
{
	int i;

	for (i = 0; i < array_size(mfg_data_handlers); i++) {
		if (packet->mfg_id == mfg_data_handlers[i].id) {
			if (!mfg_data_handlers[i].handler(packet))
				break;
		}
	}

	return 0;
}

int ble_parse_adv(const ble_packet_t *packet)
{
	const uint8_t *buf = packet->data;
	int len = packet->len;

	while (len >= 2) {
		int adlen, adtyp;

		adlen = *buf++;
		len--;

		if (!adlen || len < adlen)
			break;

		adtyp = *buf++;
		adlen--;
		len--;

		switch (adtyp) {
		case 0x09:	/* Complete Local Name */
			ble_handle_name(packet, buf, adlen);
			break;

		case 0xff:	/* Manufacturer Specific Data */
			if (adlen > 2) {
				ble_packet_t mfg_packet = *packet;

				mfg_packet.mfg_id = bt_get_le16(buf);
				mfg_packet.data = buf + 2;
				mfg_packet.len = adlen - 2;
				ble_handle_mfg(&mfg_packet);
			}
			break;
		}

		buf += adlen;
		len -= adlen;
	}

	return 0;
}