# zephyr-nanostack-sample

Starting point for a **Wi-SUN** application on **Zephyr RTOS**, based on the [zephyr-nanostack](https://github.com/Travail-de-Bachelor-Delay-Benoit/zephyr-nanostack) module, a port of Arm's Nanostack.

Clone this repository, build it for two boards, and you get a Wi-SUN network: a **border router** and a **node** exchanging UDP datagrams. Then replace the application part with your own.

## Content

```
zephyr-nanostack-sample/
├── west.yml                  # validated Zephyr + modules + zephyr-nanostack
├── patches/zephyr/           # Zephyr fixes required on TI CC13xx
└── app/
    ├── prj.conf              # common configuration (required, commented)
    ├── border_router.conf    # role: border router
    ├── node.conf             # role: node
    ├── Kconfig               # sample options (network name, PAN ID, UDP port…)
    ├── boards/               # per-board devicetree overlays
    └── src/
        ├── main.c            # Nanostack start-up + common Wi-SUN settings
        ├── border_router.c   # border router role: network + UDP echo
        └── node.c            # node role: join + periodic UDP datagrams
```

## Setup

Requirements: the [Zephyr SDK](https://docs.zephyrproject.org/latest/develop/toolchains/zephyr_sdk.html) (tested with 1.0.0) and [west](https://docs.zephyrproject.org/latest/develop/west/install.html).

```sh
west init -m https://github.com/Travail-de-Bachelor-Delay-Benoit/zephyr-nanostack-sample my-workspace
cd my-workspace
west update
pip install -r zephyr/scripts/requirements.txt
git -C zephyr apply ../zephyr-nanostack-sample/patches/zephyr/*.patch
```

`west update` only downloads Zephyr, the four required modules and `zephyr-nanostack`.

### Zephyr patches

On **TI CC13xx**, the Wi-SUN radio does not work with Zephyr without these fixes, which are not upstream yet:

| Patch | Fix |
|---|---|
| `0001-boards-ti-common-…` | The antenna switch stays under RF core control: without it, nothing is received |
| `0002-drivers-ieee802154-cc13xx_cc26xx_subg-…` | Frames up to 2047 bytes (without it, the EAP-TLS authentication fails); RX buffer recovery; channel 0 at 433.92 MHz |
| `0003-net-l2-ieee802154-…` | Fragmented packets are dropped instead of triggering an assertion |

**Frequency**: patch 0002 puts channel 0 at **433.92 MHz**, because the LP-CC1352P7-4 (the test board) is matched for 433 MHz. For an **LP-CC1352P7-1** (868 MHz), remove the `#define CC13XX_SUBG_TEST_433MHZ 1` line in `zephyr/drivers/ieee802154/ieee802154_cc13xx_cc26xx_subg.c`.

## Build and flash

From `my-workspace/`:

```sh
west build -b cc1352p7_lp zephyr-nanostack-sample/app -d build/br \
    -- -DEXTRA_CONF_FILE=border_router.conf
west build -b cc1352p7_lp zephyr-nanostack-sample/app -d build/node \
    -- -DEXTRA_CONF_FILE=node.conf

west flash -d build/br   --serial <border router probe>
west flash -d build/node --serial <node probe>
```

The probe serial numbers are shown by `ls /dev/serial/by-id/`. Serial console: 115200 baud.

**OpenOCD**: the OpenOCD shipped with the Zephyr SDK does not recognize the CC1352P7. It expects a CC13x2, and `west flash` fails with `JTAG tap: cc13x2.jrc expected … 0x0bb4102f`. Use a recent OpenOCD built from source, which has the `cc26x2x7` target:

```sh
west flash -d build/br --serial <probe> \
    --openocd /path/to/openocd/src/openocd --openocd-search /path/to/openocd/tcl
```

## What you should see

After powering up both boards, the node shows its join progress:

```
<inf> app: Joining Wi-SUN network: state 1/5     # network discovery
<inf> app: Joining Wi-SUN network: state 2/5     # EAP-TLS authentication
...
<inf> app: Interface: bootstrap ready
<inf> app: Sent "Hello #1 from node" to the border router
<inf> app: Reply from [fe80:...]: ACK BR: Hello #1 from node
```

The join takes 2 to 4 minutes, because of the random delays of the protocol.

## Adapting the sample

- **Network parameters**: `CONFIG_APP_WISUN_NETWORK_NAME`, `CONFIG_APP_WISUN_PAN_ID`, `CONFIG_APP_UDP_PORT`, `CONFIG_APP_UDP_PERIOD_MS` (see `app/Kconfig`, and `west build -t menuconfig`).
- **Your application**: replace `node_tick()` and `*_udp_received()`. These functions run in the Nanostack thread, so they can call the Nanostack socket API (`socket_api.h`) directly. From another thread, wrap every call in `nanostack_lock()` / `nanostack_unlock()`.
- **Logs**: `CONFIG_APP_LOG_LEVEL_DBG=y` for the sample, `CONFIG_NANOSTACK_LOG_LEVEL_DBG=y` for the stack, `CONFIG_NANOSTACK_BRIDGE_RADIO_FRAME_DUMP=y` to see every radio frame.
- **Backbone**: the border router has a dummy backbone interface. To connect the Wi-SUN network to a real network, replace it with the module's Ethernet bridge (`setup_nanostack_bridge()`).
- **Another board**: add its HAL to `west.yml` and an overlay in `app/boards/<board>.overlay` that selects the sub-GHz radio as `zephyr,ieee802154`. Only the TI CC1352P7 has been tested.

## Limitations

- **Single channel, no frequency hopping**: the Zephyr CC13xx driver only computes the frequency of channel 0, so the network is not Wi-SUN FAN compliant.
- **Public test certificates** (`wisun_certificates.h`): never use them in production. Replace them with your own PKI.
- See the [zephyr-nanostack](https://github.com/Travail-de-Bachelor-Delay-Benoit/zephyr-nanostack) README for the other limitations of the port.

## License

MIT, see `LICENSE`.
