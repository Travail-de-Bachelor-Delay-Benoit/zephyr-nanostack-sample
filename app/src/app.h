/* SPDX-License-Identifier: MIT */

/*
 * Interface between the common part of the sample (main.c) and the role
 * selected with Kconfig (border_router.c or node.c).
 */

#ifndef APP_H_
#define APP_H_

#include <stdbool.h>
#include <stdint.h>

#include "net_interface.h"
#include "socket_api.h"

/* Room for "xxxx:xxxx:xxxx:xxxx:xxxx:xxxx:xxxx:xxxx" */
#define APP_IPV6_STR_LEN 40

/** Format an IPv6 address (16 bytes) into @p buf. */
const char *app_ipv6_str(const uint8_t *addr, char *buf);

/** What the selected role provides to the common part. */
struct app_role {
	/** Name shown in the logs */
	const char *name;
	/** Nanostack bootstrap mode (border router or router) */
	net_6lowpan_mode_e mode;
	/** Own certificate and private key for EAP-TLS */
	const uint8_t *cert;
	uint16_t cert_len;
	const uint8_t *key;
	uint16_t key_len;

	/** Called from main(), before the Nanostack event loop starts. Optional. */
	int (*init)(void);
	/** Called after the common Wi-SUN settings, before the interface goes up. Optional. */
	int (*start)(int8_t if_id);
	/** UDP datagram received on CONFIG_APP_UDP_PORT. */
	void (*udp_received)(int8_t socket_id, const ns_address_t *src, const uint8_t *data,
			     int16_t len);
	/** Called every 3 s, with the connection state. Optional. */
	void (*tick)(int8_t if_id, int8_t socket_id, bool connected);
	/** Interface status change (connection lost, scan failed...). Optional. */
	void (*status)(int8_t if_id, arm_nwk_interface_status_type_e status);
};

/** Defined by border_router.c or node.c */
extern const struct app_role app_role;

#endif /* APP_H_ */
