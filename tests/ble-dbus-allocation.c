/* Run with: cc -ffunction-sections -fdata-sections -DVERSION=\"test\" -Isrc -Iext/velib/inc $(pkg-config --cflags dbus-1) tests/ble-dbus-allocation.c -Wl,--gc-sections -lbluetooth -o /tmp/ble-dbus-allocation-test && /tmp/ble-dbus-allocation-test */
#include <assert.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static void *fail_malloc(size_t size);
static void *fail_calloc(size_t count, size_t size);

#define malloc fail_malloc
#define calloc fail_calloc
#include "../src/ble-dbus.c"
#undef malloc
#undef calloc

static VeItemCtx item_context;
static int fail_alloc = 1;
static int fail_lookup;
static char published[128];
static int publish_count;
static int send_count;

static void *fail_malloc(size_t size)
{
	return fail_alloc ? NULL : malloc(size);
}

static void *fail_calloc(size_t count, size_t size)
{
	return fail_alloc ? NULL : calloc(count, size);
}

void pltExit(int code) { exit(code); }
VeItemCtx *veItemCtx(struct VeItem *item) { (void)item; return &item_context; }
const char *veItemId(struct VeItem *item) { (void)item; return "test"; }
veBool veItemSetAboutToRemoved(struct VeItem *item, VeItemAboutToBeRemoved *fun)
{
	(void)item;
	(void)fun;
	return veTrue;
}
struct VeItem *veItemByUid(struct VeItem *item, const char *uid)
{
	(void)uid;
	return fail_lookup ? NULL : item;
}
veBool veItemOwnerSet(struct VeItem *item, VeVariant *variant)
{
	(void)item;
	if (variant->type.tp == VE_HEAP_STR) {
		snprintf(published, sizeof(published), "%s", (char *)variant->value.Ptr);
		publish_count++;
		free(variant->value.Ptr);
	}
	return veTrue;
}
void veVariantFree(VeVariant *variant) { free(variant->value.Ptr); }
size_t veItemUid(struct VeItem *item, char *uid, size_t len)
{
	(void)item;
	if (len)
		uid[0] = '\0';
	return 0;
}
void veItemSendPendingChanges(struct VeItem *item) { (void)item; send_count++; }
struct VeItem *veItemFirstChild(struct VeItem *parent) { return parent; }
struct VeItem *veItemNextChild(struct VeItem *child) { (void)child; return NULL; }
struct VeItem *get_control(void) { return (struct VeItem *)&item_context; }
void veItemDeleteBranch(struct VeItem *item) { (void)item; assert(0); }
veBool veItemSetChanged(struct VeItem *item, VeItemValueChanged *fun)
{
	(void)item;
	(void)fun;
	return veTrue;
}
struct VeDbus *veItemDbus(struct VeItem *item) { (void)item; return NULL; }
void veDbusDisconnect(struct VeDbus *dbus) { (void)dbus; assert(0); }
VeVariant *veVariantSn32(VeVariant *variant, sn32 value)
{
	variant->type.tp = VE_SN32;
	variant->value.SN32 = value;
	return variant;
}

static void test_failure(int which)
{
	struct device device = { 0 };
	struct VeItem *item = (struct VeItem *)&item_context;
	ble_packet_t packet = { .source = DATA_SOURCE_BLE };
	pid_t child = fork();
	int status;

	assert(child >= 0);
	if (!child) {
		item_context.ptr = &device;
		if (which == 0)
			alloc_item_data(item, 1, NULL);
		else if (which == 1)
			publish_sources(&device);
		else if (which == 2)
			record_data_source(item, &packet);
		else {
			fail_alloc = 0;
			fail_lookup = 1;
			device.ctl = item;
			publish_sources(&device);
		}
		_exit(0);
	}

	assert(waitpid(child, &status, 0) == child);
	assert(WIFEXITED(status) && WEXITSTATUS(status) == 1);
}

static void test_expiry(void)
{
	struct VeItem *item = (struct VeItem *)&item_context;
	struct device device = { .ctl = item };
	struct observed_source *local = calloc(1, sizeof(*local));
	struct observed_source *gateway = calloc(1, sizeof(*gateway));
	struct observed_source *second_gateway = calloc(1, sizeof(*second_gateway));

	assert(local && gateway && second_gateway);
	fail_alloc = 0;
	devices = item;
	item_context.ptr = &device;
	device.sources = local;
	local->type = DATA_SOURCE_BLE;
	local->next = gateway;
	gateway->type = DATA_SOURCE_GATEWAY;
	gateway->last_seen = 1;
	gateway->next = second_gateway;
	second_gateway->type = DATA_SOURCE_GATEWAY;
	second_gateway->has_source_addr = veTrue;
	second_gateway->source_addr.b[0] = 7;
	second_gateway->last_seen = 100;
	tick = 0;
	publish_count = 0;
	send_count = 0;

	for (int i = 0; i < SOURCE_TIMEOUT_TICKS - 1; i++)
		ble_dbus_tick();
	assert(device.sources == local);
	assert(publish_count == 0);
	assert(send_count == 2);

	ble_dbus_tick();
	assert(device.sources == gateway);
	assert(!strcmp(published, "Bridge, Bridge (00:00:00:00:00:07)"));
	assert(publish_count == 1);
	assert(send_count == 3);

	for (int i = 0; i < 10 * TICKS_PER_SEC - 1; i++)
		ble_dbus_tick();
	assert(device.sources == gateway);
	assert(publish_count == 1);
	assert(send_count == 3);

	ble_dbus_tick();
	assert(!device.sources);
	assert(!strcmp(published, ""));
	assert(publish_count == 2);
	assert(send_count == 4);
}

static void test_bridge_sources(void)
{
	struct VeItem *item = (struct VeItem *)&item_context;
	struct device device = { .ctl = item };
	ble_packet_t packet = {
		.source = DATA_SOURCE_GATEWAY,
		.has_source_addr = true,
		.source_addr = { .b = { 1, 2, 3, 4, 5, 6 } },
	};

	fail_alloc = 0;
	item_context.ptr = &device;
	publish_count = 0;
	record_data_source(item, &packet);
	assert(!strcmp(published, "Bridge (06:05:04:03:02:01)"));
	record_data_source(item, &packet);
	assert(publish_count == 1);
	packet.source_addr.b[0] = 7;
	record_data_source(item, &packet);
	assert(!strcmp(published, "Bridge (06:05:04:03:02:01), Bridge (06:05:04:03:02:07)"));
	packet.has_source_addr = false;
	record_data_source(item, &packet);
	assert(!strcmp(published, "Bridge (06:05:04:03:02:01), Bridge (06:05:04:03:02:07), Bridge"));

	while (device.sources) {
		struct observed_source *source = device.sources;
		device.sources = source->next;
		free(source);
	}
}

static void test_local_sources(void)
{
	struct VeItem *item = (struct VeItem *)&item_context;
	struct device device = { .ctl = item };
	ble_packet_t packet = {
		.source = DATA_SOURCE_BLE,
		.has_source_addr = true,
		.source_addr = { .b = { 1, 2, 3, 4, 5, 6 } },
	};

	fail_alloc = 0;
	item_context.ptr = &device;
	publish_count = 0;
	tick = 0;
	record_data_source(item, &packet);
	assert(!strcmp(published, "Local (06:05:04:03:02:01)"));
	record_data_source(item, &packet);
	assert(publish_count == 1);

	tick = 4 * TICKS_PER_SEC;
	packet.source_addr.b[0] = 7;
	record_data_source(item, &packet);
	assert(!strcmp(published, "Local (06:05:04:03:02:01), Local (06:05:04:03:02:07)"));

	packet.source = DATA_SOURCE_GATEWAY;
	record_data_source(item, &packet);
	assert(!strcmp(published, "Local (06:05:04:03:02:01), Local (06:05:04:03:02:07), Bridge (06:05:04:03:02:07)"));

	tick = SOURCE_TIMEOUT_TICKS;
	expire_sources(&device);
	assert(!strcmp(published, "Local (06:05:04:03:02:07), Bridge (06:05:04:03:02:07)"));

	packet.source = DATA_SOURCE_BLE;
	packet.has_source_addr = false;
	record_data_source(item, &packet);
	assert(!strcmp(published, "Local (06:05:04:03:02:07), Bridge (06:05:04:03:02:07), Local"));

	while (device.sources) {
		struct observed_source *source = device.sources;
		device.sources = source->next;
		free(source);
	}
}

int main(void)
{
	for (int i = 0; i < 4; i++)
		test_failure(i);
	test_expiry();
	test_bridge_sources();
	test_local_sources();
	return 0;
}
