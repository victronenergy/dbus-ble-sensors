#include <stdio.h>
#include <stdint.h>

#include <velib/utils/ve_item_utils.h>
#include <velib/vecan/products.h>

#include "ble-dbus.h"
#include "ruuvi.h"
#include "temperature.h"

static const struct reg_info ruuvi_rawv2[] = {
	{
		.type	= VE_SN16,
		.offset	= 1,
		.scale	= 200,
		.inval	= 0x8000,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "Temperature",
		.format	= &veUnitCelsius1Dec,
	},
	{
		.type	= VE_UN16,
		.offset	= 3,
		.scale	= 400,
		.inval	= 0xffff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "Humidity",
		.format	= &veUnitPercentage,
	},
	{
		.type	= VE_UN16,
		.offset	= 5,
		.scale	= 100,
		.bias	= 500,
		.inval	= 0xffff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "Pressure",
		.format	= &veUnitHectoPascal,
	},
	{
		.type	= VE_SN16,
		.offset	= 7,
		.scale	= 1000,
		.inval	= 0x8000,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "AccelX",
		.format	= &veUnitG2Dec,
	},
	{
		.type	= VE_SN16,
		.offset	= 9,
		.scale	= 1000,
		.inval	= 0x8000,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "AccelY",
		.format	= &veUnitG2Dec,
	},
	{
		.type	= VE_SN16,
		.offset	= 11,
		.scale	= 1000,
		.inval	= 0x8000,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "AccelZ",
		.format	= &veUnitG2Dec,
	},
	{
		.type	= VE_UN16,
		.offset	= 13,
		.shift	= 5,
		.bits	= 11,
		.scale	= 1000,
		.bias	= 1.6,
		.inval	= 0x3ff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "BatteryVoltage",
		.format	= &veUnitVolt2Dec,
	},
	{
		.type	= VE_UN8,
		.offset	= 14,
		.shift	= 0,
		.bits	= 5,
		.scale	= 0.5,
		.bias	= -40,
		.inval	= 0x1f,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "TxPower",
		.format	= &veUnitdBm,
	},
	{
		.type	= VE_UN16,
		.offset	= 16,
		.inval	= 0xffff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "SeqNo",
		.format	= &veUnitNone,
	},
};

static float ruuvi_lowbat(struct VeItem *root, const struct alarm *alarm)
{
	struct VeItem *temp;
	VeVariant val;
	float low = 2.5;

	temp = veItemByUid(root, "Temperature");
	if (!temp)
		return low;

	veItemLocalValue(temp, &val);
	veVariantToFloat(&val);

	if (val.value.Float < -20)
		low = 2.0;
	else if (val.value.Float < 0)
		low = 2.3;

	return low;
}

static const struct alarm ruuvi_alarms[] = {
	{
		.name	= "LowBattery",
		.item	= "BatteryVoltage",
		.hyst	= 0.4,
		.get_level = ruuvi_lowbat,
	},
};

static const struct dev_info ruuvi_tag = {
	.dev_class	= &temperature_class,
	.product_id	= VE_PROD_ID_RUUVI_TAG,
	.dev_instance	= 20,
	.dev_prefix	= "ruuvi_",
	.num_regs	= array_size(ruuvi_rawv2),
	.regs		= ruuvi_rawv2,
	.num_alarms	= array_size(ruuvi_alarms),
	.alarms		= ruuvi_alarms,
	.seqnr_bits	= 16,
	.seqnr_window	= 100,
};

static int ruuvi_xlate_9bit(struct VeItem *root, VeVariant *val, uint64_t rv,
			    int flag_bit)
{
	uint32_t flags = veItemValueInt(root, "Flags");
	uint32_t value;

	if (flags > 255)
		return -1;

	value = (rv << 1) | ((flags >> flag_bit) & 1);

	if (value == 0x1ff)
		return -1;

	veVariantUn32(val, value);

	return 0;
}

static int ruuvi_xlate_voc(struct VeItem *root, VeVariant *val, uint64_t rv)
{
	return ruuvi_xlate_9bit(root, val, rv, 6);
}

static int ruuvi_xlate_nox(struct VeItem *root, VeVariant *val, uint64_t rv)
{
	return ruuvi_xlate_9bit(root, val, rv, 7);
}

static int ruuvi_xlate_lum(struct VeItem *root, VeVariant *val, uint64_t rv)
{
	float scale = 16 / M_LOG2E / 254;
	float lux = expf((uint8_t)rv * scale) - 1;

	veVariantFloat(val, lux);

	return 0;
}

/*
 * The Ruuvi Indoor Air Quality Score is not part of the broadcast
 * payload, only its inputs (PM2.5, CO2) are. It is derived the same
 * way Ruuvi's own apps do it: scale each pollutant to a 0-100 axis
 * relative to a clean-air baseline, then combine as a geometric
 * distance from perfect (100) air. See:
 * https://docs.ruuvi.com/ruuvi-air-firmware/ruuvi-indoor-air-quality-score-iaqs
 */
static int ruuvi_calc_iaqs(struct VeItem *root, VeVariant *val, uint64_t rv)
{
	VE_UNUSED(rv);

	struct VeItem *pm25_item;
	struct VeItem *co2_item;
	VeVariant pm25v;
	VeVariant co2v;
	float pm25;
	float co2;
	float dx;
	float dy;
	float r;

	pm25_item = veItemByUid(root, "PM25");
	co2_item = veItemByUid(root, "CO2");
	if (!pm25_item || !co2_item)
		return -1;

	veItemLocalValue(pm25_item, &pm25v);
	veItemLocalValue(co2_item, &co2v);

	if (!veVariantIsValid(&pm25v) || !veVariantIsValid(&co2v))
		return -1;

	veVariantToFloat(&pm25v);
	veVariantToFloat(&co2v);
	pm25 = pm25v.value.Float;
	co2 = co2v.value.Float;

	if (pm25 < 0)
		pm25 = 0;
	if (pm25 > 60)
		pm25 = 60;
	if (co2 < 420)
		co2 = 420;
	if (co2 > 2300)
		co2 = 2300;

	dx = pm25 * (100.0f / 60);
	dy = (co2 - 420) * (100.0f / 1880);
	r = sqrtf(dx * dx + dy * dy);
	if (r > 100)
		r = 100;

	veVariantUn32(val, (uint32_t)(100 - r + 0.5f));

	return 0;
}

/* Format 6 (Bluetooth 4 compatible) */
static const struct reg_info ruuvi_format6[] = {
	{
		.type	= VE_SN16,
		.offset	= 1,
		.scale	= 200,
		.inval	= 0x8000,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "Temperature",
		.format	= &veUnitCelsius1Dec,
	},
	{
		.type	= VE_UN16,
		.offset	= 3,
		.scale	= 400,
		.inval	= 0xffff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "Humidity",
		.format	= &veUnitPercentage,
	},
	{
		.type	= VE_UN16,
		.offset	= 5,
		.scale	= 100,
		.bias	= 500,
		.inval	= 0xffff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "Pressure",
		.format	= &veUnitHectoPascal,
	},
	{
		.type	= VE_UN16,
		.offset	= 7,
		.scale	= 10,
		.inval	= 0xffff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "PM25",
		.format	= &veUnitUgM3,
	},
	{
		.type	= VE_UN16,
		.offset	= 9,
		.inval	= 0xffff,
		.flags	= REG_FLAG_BIG_ENDIAN | REG_FLAG_INVALID,
		.name	= "CO2",
		.format	= &veUnitPPM,
	},
	{
		.type	= VE_UN8,
		.offset	= 16,
		.name	= "Flags",
		.format	= &veUnitNone,
	},
	{
		.type	= VE_UN8,
		.offset	= 11,
		.xlate	= ruuvi_xlate_voc,
		.name	= "VOC",
		.format	= &veUnitIndex,
	},
	{
		.type	= VE_UN8,
		.offset	= 12,
		.xlate	= ruuvi_xlate_nox,
		.name	= "NOX",
		.format	= &veUnitIndex,
	},
	{
		.type	= VE_UN8,
		.offset	= 13,
		.inval	= 0xff,
		.flags	= REG_FLAG_INVALID,
		.xlate	= ruuvi_xlate_lum,
		.name	= "Luminosity",
		.format	= &veUnitLux,
	},
	{
		.type	= VE_UN8,
		.offset	= 15,
		.name	= "SeqNo",
		.format	= &veUnitNone,
	},
	{
		.type	= VE_UN8,
		.flags	= REG_FLAG_CALCULATED,
		.xlate	= ruuvi_calc_iaqs,
		.name	= "IAQS",
		.format	= &veUnitIndex,
	},
};

/*
 * IAQS level boundaries, as documented at:
 * https://docs.ruuvi.com/ruuvi-air-firmware/ruuvi-indoor-air-quality-score-iaqs
 */
static const char *ruuvi_iaqs_quality(uint32_t score)
{
	if (score >= 90)
		return "Excellent";
	if (score >= 80)
		return "Good";
	if (score >= 50)
		return "Fair";
	if (score >= 10)
		return "Poor";

	return "Very poor";
}

static size_t ruuvi_iaqs_fmt(VeVariant *var, void const *ctx, char *buf,
			     size_t len)
{
	VE_UNUSED(ctx);

	VeVariant v = *var;

	if (!veVariantIsValid(var))
		return snprintf(buf, len, "%s", "");

	veVariantToN32(&v);

	return snprintf(buf, len, "%u/100 (%s)", v.value.UN32,
			ruuvi_iaqs_quality(v.value.UN32));
}

static int ruuvi_air_init(struct VeItem *root, const void *data)
{
	VE_UNUSED(data);

	struct VeItem *iaqs = veItemByUid(root, "IAQS");
	if (iaqs)
		veItemSetFmt(iaqs, ruuvi_iaqs_fmt, NULL);

	return 0;
}

static const struct dev_info ruuvi_air = {
	.dev_class	= &temperature_class,
	.product_id	= VE_PROD_ID_RUUVI_AIR,
	.dev_instance	= 20,
	.dev_prefix	= "ruuvi_",
	.num_regs	= array_size(ruuvi_format6),
	.regs		= ruuvi_format6,
	.seqnr_bits	= 8,
	.seqnr_window	= 30,
	.init		= ruuvi_air_init,
};

int ruuvi_handle_mfg(const ble_packet_t *packet)
{
	const bdaddr_t *addr = &packet->addr;
	const uint8_t *buf = packet->data;
	int len = packet->len;
	const uint8_t *mac = addr->b;
	const struct dev_info *info;
	struct VeItem *root;
	char name[16];
	char dev[16];
	char *label;
	uint16_t seqno;

	if (len < 1)
		return -1;

	switch (buf[0]) {
	case 5:			/* Format 5, aka RAWv2 */
		if (len != 24)
			return -1;

		info = &ruuvi_tag;
		label = "Ruuvi";
		seqno = (buf[16] << 8) | buf[17];
		break;

	case 6:			/* Format 6 */
		if (len != 20)
			return -1;

		info = &ruuvi_air;
		label = "Ruuvi Air";
		seqno = buf[15];
		break;

	default:
		return -1;
	}

	snprintf(dev, sizeof(dev), "%02x%02x%02x%02x%02x%02x",
		 mac[5], mac[4], mac[3], mac[2], mac[1], mac[0]);

	root = ble_dbus_create(dev, info, NULL, packet);
	if (!root)
		return -1;

	if (ble_dbus_check_dup_seq(root, packet->source, seqno))
		return 0;

	snprintf(name, sizeof(name), "%s %02X%02X", label, mac[1], mac[0]);
	ble_dbus_set_name(root, name, NAME_ORIG_DEVICE);

	if (!ble_dbus_is_enabled(root))
		return 0;

	ble_dbus_set_regs(root, buf, len);
	ble_dbus_update(root);

	return 0;
}
