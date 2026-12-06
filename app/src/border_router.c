/* SPDX-License-Identifier: MIT */

/*
 * Border router role: starts the Wi-SUN network (EAP-TLS authenticator,
 * RPL root) and answers every UDP datagram it receives.
 */

#include <stdio.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "ethernet_mac_api.h"
#include "wisun_certificates.h"
#include "ws_bbr_api.h"

#include "app.h"

LOG_MODULE_DECLARE(app, CONFIG_APP_LOG_LEVEL);

/*
 * Backbone interface. ws_bbr_start() needs one to route between the Wi-SUN
 * network and the outside. The sample has no real backbone: this Ethernet
 * interface drops everything it is asked to send. Replace it with
 * setup_nanostack_bridge() (Ethernet bridge) to reach a real network.
 */
static eth_mac_api_t backbone_api;
static uint8_t backbone_mac[6] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};
static int8_t backbone_if_id = -1;

static int8_t backbone_mac48_get(const eth_mac_api_t *api, uint8_t *mac)
{
	ARG_UNUSED(api);

	memcpy(mac, backbone_mac, sizeof(backbone_mac));
	return 0;
}

static int8_t backbone_mac48_set(const eth_mac_api_t *api, const uint8_t *mac)
{
	ARG_UNUSED(api);

	memcpy(backbone_mac, mac, sizeof(backbone_mac));
	return 0;
}

/* EUI-64 interface identifier derived from the MAC-48 address (RFC 4291) */
static int8_t backbone_iid64_get(const eth_mac_api_t *api, uint8_t *iid)
{
	ARG_UNUSED(api);

	iid[0] = backbone_mac[0] ^ 0x02;
	iid[1] = backbone_mac[1];
	iid[2] = backbone_mac[2];
	iid[3] = 0xFF;
	iid[4] = 0xFE;
	iid[5] = backbone_mac[3];
	iid[6] = backbone_mac[4];
	iid[7] = backbone_mac[5];
	return 0;
}

static void backbone_data_req(const eth_mac_api_t *api, const eth_data_req_t *data)
{
	ARG_UNUSED(api);
	ARG_UNUSED(data);
}

static int8_t backbone_mac_initialize(eth_mac_api_t *api, eth_mac_data_confirm *conf_cb,
				      eth_mac_data_indication *ind_cb, uint8_t parent_id)
{
	api->parent_id = parent_id;
	api->data_conf_cb = conf_cb;
	api->data_ind_cb = ind_cb;
	return 0;
}

static int br_init(void)
{
	backbone_api.data_req = backbone_data_req;
	backbone_api.mac_initialize = backbone_mac_initialize;
	backbone_api.mac48_get = backbone_mac48_get;
	backbone_api.mac48_set = backbone_mac48_set;
	backbone_api.iid64_get = backbone_iid64_get;
	backbone_api.address_resolution_needed = true;

	backbone_if_id = arm_nwk_interface_ethernet_init(&backbone_api, "eth0");
	if (backbone_if_id < 0) {
		LOG_ERR("Cannot create the backbone interface: %d", backbone_if_id);
		return -EIO;
	}
	arm_nwk_interface_configure_ipv6_bootstrap_set(backbone_if_id,
						       NET_IPV6_BOOTSTRAP_AUTONOMOUS, NULL);
	arm_nwk_interface_up(backbone_if_id);
	return 0;
}

static int br_start(int8_t if_id)
{
	int ret;

	ret = ws_bbr_pan_configuration_set(if_id, CONFIG_APP_WISUN_PAN_ID);
	if (ret == 0) {
		ret = ws_bbr_configure(if_id, BBR_ULA_C | BBR_DEFAULT_ROUTE);
	}
	if (ret == 0) {
		ret = ws_bbr_start(if_id, backbone_if_id);
	}
	return ret;
}

/* Echo: answer "ACK BR: <message>" to the sender */
static void br_udp_received(int8_t socket_id, const ns_address_t *src, const uint8_t *data,
			    int16_t len)
{
	char addr[APP_IPV6_STR_LEN];
	char reply[64];
	int reply_len;

	LOG_INF("UDP from [%s]:%u: %s", app_ipv6_str(src->address, addr), src->identifier,
		(const char *)data);

	reply_len = snprintf(reply, sizeof(reply), "ACK BR: %.*s", len, (const char *)data);
	if (reply_len > (int)sizeof(reply) - 1) {
		reply_len = sizeof(reply) - 1;
	}
	if (socket_sendto(socket_id, (ns_address_t *)src, reply, reply_len) != 0) {
		LOG_WRN("Cannot send the reply");
	}
}

const struct app_role app_role = {
	.name = "border router",
	.mode = NET_6LOWPAN_BORDER_ROUTER,
	.cert = WISUN_SERVER_CERTIFICATE,
	.cert_len = sizeof(WISUN_SERVER_CERTIFICATE),
	.key = WISUN_SERVER_KEY,
	.key_len = sizeof(WISUN_SERVER_KEY),
	.init = br_init,
	.start = br_start,
	.udp_received = br_udp_received,
};
