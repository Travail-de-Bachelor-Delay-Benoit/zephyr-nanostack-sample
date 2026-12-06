/* SPDX-License-Identifier: MIT */

/*
 * Nanostack Wi-SUN sample, common part: Nanostack start-up, radio bridge,
 * Wi-SUN settings shared by every device of the network, UDP socket and
 * periodic tick. The role-specific parts are in border_router.c or node.c.
 */

#include <stdio.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "bridge_l2_radio.h"
#include "event_loop.h"
#include "eventOS_event.h"
#include "eventOS_event_timer.h"
#include "eventOS_scheduler.h"
#include "nsdynmemLIB.h"
#include "wisun_certificates.h"
#include "ws_management_api.h"
#include "zephyr_port.h"

#include "app.h"

LOG_MODULE_REGISTER(app, CONFIG_APP_LOG_LEVEL);

/* Application event types: above the Nanostack ones (ARM_LIB_*) */
#define APP_EVENT_TICK 100
#define APP_TICK_MS    3000

static uint8_t ns_heap[CONFIG_APP_NANOSTACK_HEAP_SIZE] __aligned(8);

static int8_t app_tasklet_id = -1;
static int8_t app_if_id = -1;
static int8_t app_socket = -1;
static bool app_connected;

const char *app_ipv6_str(const uint8_t *addr, char *buf)
{
	snprintf(buf, APP_IPV6_STR_LEN,
		 "%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x:%02x%02x", addr[0],
		 addr[1], addr[2], addr[3], addr[4], addr[5], addr[6], addr[7], addr[8], addr[9],
		 addr[10], addr[11], addr[12], addr[13], addr[14], addr[15]);
	return buf;
}

static const char *nwk_status_str(arm_nwk_interface_status_type_e status)
{
	switch (status) {
	case ARM_NWK_BOOTSTRAP_READY:
		return "bootstrap ready";
	case ARM_NWK_RPL_INSTANCE_FLOODING_READY:
		return "RPL instance flooding ready";
	case ARM_NWK_SET_DOWN_COMPLETE:
		return "interface down";
	case ARM_NWK_NWK_SCAN_FAIL:
		return "network scan failed";
	case ARM_NWK_IP_ADDRESS_ALLOCATION_FAIL:
		return "IP address allocation failed";
	case ARM_NWK_DUPLICATE_ADDRESS_DETECTED:
		return "duplicate address";
	case ARM_NWK_AUHTENTICATION_START_FAIL:
		return "authentication start failed";
	case ARM_NWK_AUHTENTICATION_FAIL:
		return "authentication failed";
	case ARM_NWK_NWK_CONNECTION_DOWN:
		return "connection down";
	case ARM_NWK_NWK_PARENT_POLL_FAIL:
		return "parent poll failed";
	case ARM_NWK_PHY_CONNECTION_DOWN:
		return "PHY connection down";
	default:
		return "unknown";
	}
}

static void print_addresses(int8_t if_id)
{
	uint8_t addr[16];
	char str[APP_IPV6_STR_LEN];
	int n = 0;

	while (arm_net_address_list_get_next(if_id, &n, addr) == 0) {
		LOG_INF("  address %s", app_ipv6_str(addr, str));
	}
}

static void socket_cb(void *cb_data)
{
	socket_callback_t *cb = cb_data;

	if (cb->event_type == SOCKET_DATA) {
		uint8_t buf[128];
		ns_address_t src;
		int16_t len = socket_recvfrom(cb->socket_id, buf, sizeof(buf) - 1, 0, &src);

		if (len > 0) {
			buf[len] = '\0';
			app_role.udp_received(cb->socket_id, &src, buf, len);
		}
	} else if (cb->event_type == SOCKET_TX_FAIL) {
		LOG_WRN("UDP send failed");
	}
}

/* Run a Nanostack configuration call: stop at the first error */
#define WISUN_CALL(call)                                                                           \
	do {                                                                                       \
		int ret_ = (call);                                                                 \
		if (ret_ != 0) {                                                                   \
			LOG_ERR("%s failed: %d", #call, ret_);                                     \
			return ret_;                                                               \
		}                                                                                  \
	} while (0)

/*
 * Wi-SUN settings that every device of the network must share. The single
 * channel is a limitation of the Zephyr CC13xx radio driver, which only
 * computes the frequency of channel 0: no frequency hopping.
 */
static int wisun_configure(int8_t if_id)
{
	arm_certificate_entry_s root = {
		.cert = WISUN_ROOT_CERTIFICATE,
		.cert_len = sizeof(WISUN_ROOT_CERTIFICATE),
	};
	arm_certificate_entry_s own = {
		.cert = app_role.cert,
		.cert_len = app_role.cert_len,
		.key = app_role.key,
		.key_len = app_role.key_len,
	};
	uint32_t channel_mask[8] = {BIT(0)};

	/* The bridge setup leaves the interface configured for plain 6LoWPAN */
	arm_nwk_interface_down(if_id);

	WISUN_CALL(arm_nwk_interface_configure_6lowpan_bootstrap_set(if_id, app_role.mode,
								     NET_6LOWPAN_WS));
	WISUN_CALL(arm_network_trusted_certificate_add(&root));
	WISUN_CALL(arm_network_own_certificate_add(&own));
	WISUN_CALL(ws_management_node_init(if_id, REG_DOMAIN_EU, CONFIG_APP_WISUN_NETWORK_NAME,
					   bridge_l2_radio_fhss_timer_get()));
	/* EU band, operating class 2, mode 1a */
	WISUN_CALL(ws_management_regulatory_domain_set(if_id, REG_DOMAIN_EU, 2, OPERATING_MODE_1a));
	/* Short discovery timings for a small network (seconds instead of minutes) */
	WISUN_CALL(ws_management_network_size_set(if_id, NETWORK_SIZE_SMALL));
	WISUN_CALL(ws_management_channel_mask_set(if_id, channel_mask));
	WISUN_CALL(ws_management_fhss_unicast_channel_function_configure(if_id, 0, 0, 0));
	WISUN_CALL(ws_management_fhss_broadcast_channel_function_configure(if_id, 0, 0, 0, 0));

	/* Wi-SUN secures the link itself, from the keys negotiated by EAP-TLS */
	arm_nwk_link_layer_security_mode(if_id, NET_SEC_MODE_NO_LINK_SECURITY, 0, NULL);

	if (app_role.start != NULL) {
		WISUN_CALL(app_role.start(if_id));
	}

	WISUN_CALL(arm_nwk_interface_up(if_id));
	return 0;
}

static void app_tasklet(arm_event_s *event)
{
	switch (event->event_type) {
	case ARM_LIB_TASKLET_INIT_EVENT:
		app_socket = socket_open(SOCKET_UDP, CONFIG_APP_UDP_PORT, socket_cb);
		if (app_socket < 0) {
			LOG_ERR("Cannot open the UDP socket: %d", app_socket);
		}

		if (wisun_configure(app_if_id) == 0) {
			LOG_INF("Wi-SUN %s started, network \"%s\"", app_role.name,
				CONFIG_APP_WISUN_NETWORK_NAME);
		}
		eventOS_event_timer_request(0, APP_EVENT_TICK, app_tasklet_id, APP_TICK_MS);
		break;

	case ARM_LIB_NWK_INTERFACE_EVENT: {
		arm_nwk_interface_status_type_e status = event->event_data;

		LOG_INF("Interface: %s", nwk_status_str(status));
		app_connected = (status == ARM_NWK_BOOTSTRAP_READY);
		if (app_connected) {
			print_addresses(app_if_id);
		}
		if (app_role.status != NULL) {
			app_role.status(app_if_id, status);
		}
		break;
	}

	case APP_EVENT_TICK:
		if (app_role.tick != NULL) {
			app_role.tick(app_if_id, app_socket, app_connected);
		}
		eventOS_event_timer_request(0, APP_EVENT_TICK, app_tasklet_id, APP_TICK_MS);
		break;

	default:
		break;
	}
}

int main(void)
{
	int ret;

	LOG_INF("Nanostack Wi-SUN sample: %s", app_role.name);

	nanostack_trace_init();
	ns_dyn_mem_init(ns_heap, sizeof(ns_heap), NULL, NULL);
	eventOS_scheduler_init();

	if (app_role.init != NULL) {
		ret = app_role.init();
		if (ret < 0) {
			return ret;
		}
	}

	app_if_id = setup_nanostack_bridge_radio();
	if (app_if_id < 0) {
		return app_if_id; /* cause already logged by the bridge */
	}

	app_tasklet_id = eventOS_event_handler_create(app_tasklet, ARM_LIB_TASKLET_INIT_EVENT);
	nanostack_event_loop_start();

	return 0;
}
