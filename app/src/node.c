/* SPDX-License-Identifier: MIT */

/*
 * Node role: joins the Wi-SUN network, then sends a UDP datagram to its
 * parent every CONFIG_APP_UDP_PERIOD_MS and logs the answers.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "eventOS_event_timer.h"
#include "wisun_certificates.h"
#include "ws_management_api.h"

#include "app.h"

LOG_MODULE_DECLARE(app, CONFIG_APP_LOG_LEVEL);

static uint32_t sent_count;
static int64_t next_send_ms;

/*
 * While joining, show the Wi-SUN join state (1: discovery, 2: EAP-TLS
 * authentication, 3: PAN configuration, 4: RPL routing, 5: operational).
 * Once connected, send a datagram to the parent: in a single-hop network,
 * the parent is the border router.
 */
static void node_tick(int8_t if_id, int8_t socket_id, bool connected)
{
	ws_stack_info_t info;
	bool have_info = (ws_stack_info_get(if_id, &info) == 0);
	ns_address_t dst = {
		.type = ADDRESS_IPV6,
		.identifier = CONFIG_APP_UDP_PORT,
	};
	char msg[48];
	int len;

	if (!connected || !have_info) {
		LOG_INF("Joining Wi-SUN network: state %u/5", have_info ? info.join_state : 0);
		return;
	}

	if (socket_id < 0 || k_uptime_get() < next_send_ms) {
		return;
	}
	next_send_ms = k_uptime_get() + CONFIG_APP_UDP_PERIOD_MS;

	memcpy(dst.address, info.parent, sizeof(dst.address));
	len = snprintf(msg, sizeof(msg), "Hello #%u from node", ++sent_count);

	if (socket_sendto(socket_id, &dst, msg, len) == 0) {
		LOG_INF("Sent \"%s\" to the border router", msg);
	} else {
		LOG_WRN("Cannot send datagram #%u", sent_count);
	}
}

static void node_udp_received(int8_t socket_id, const ns_address_t *src, const uint8_t *data,
			      int16_t len)
{
	char addr[APP_IPV6_STR_LEN];

	ARG_UNUSED(socket_id);
	ARG_UNUSED(len);

	LOG_INF("Reply from [%s]: %s", app_ipv6_str(src->address, addr), (const char *)data);
}

/* After a lost connection or a failed scan, take the interface down and up again */
static void node_status(int8_t if_id, arm_nwk_interface_status_type_e status)
{
	switch (status) {
	case ARM_NWK_NWK_SCAN_FAIL:
	case ARM_NWK_NWK_CONNECTION_DOWN:
		LOG_WRN("Connection lost, restarting the join");
		arm_nwk_interface_down(if_id);
		break;
	case ARM_NWK_SET_DOWN_COMPLETE:
		arm_nwk_interface_up(if_id);
		break;
	default:
		break;
	}
}

const struct app_role app_role = {
	.name = "node",
	.mode = NET_6LOWPAN_ROUTER,
	.cert = WISUN_CLIENT_CERTIFICATE,
	.cert_len = sizeof(WISUN_CLIENT_CERTIFICATE),
	.key = WISUN_CLIENT_KEY,
	.key_len = sizeof(WISUN_CLIENT_KEY),
	.tick = node_tick,
	.udp_received = node_udp_received,
	.status = node_status,
};
