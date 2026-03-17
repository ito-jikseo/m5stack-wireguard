#include "WireGuardPSK.h"
#include "config.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"

#include "lwip/err.h"
#include "lwip/sys.h"
#include "lwip/ip.h"
#include "lwip/netdb.h"

#include "esp32-hal-log.h"
#include "libb64/cdecode.h"

extern "C" {
#include "wireguardif.h"
#include "wireguard-platform.h"
}

// These are defined in the library's WireGuard.cpp — we use our own statics
static struct netif wg_netif_struct_psk = {0};
static struct netif *wg_netif_psk = NULL;
static struct netif *previous_default_netif_psk = NULL;
static uint8_t wireguard_peer_index_psk = WIREGUARDIF_INVALID_INDEX;

#define TAG "[WireGuardPSK] "

static int base64_decode_to_buf(const char* input, uint8_t* output, int maxLen) {
    base64_decodestate state;
    base64_init_decodestate(&state);
    int len = base64_decode_block(input, strlen(input), (char*)output, &state);
    return len;
}

void WireGuardPSK::setPresharedKey(const char* presharedKeyBase64) {
    if (presharedKeyBase64 && strlen(presharedKeyBase64) > 0) {
        int decoded = base64_decode_to_buf(presharedKeyBase64, _psk, sizeof(_psk));
        _has_psk = (decoded == 32);
        if (!_has_psk) {
            log_e(TAG "PSK decode failed (got %d bytes, expected 32)", decoded);
        }
    } else {
        _has_psk = false;
        memset(_psk, 0, sizeof(_psk));
    }
}

bool WireGuardPSK::begin(const IPAddress& localIP, const char* privateKey,
                          const char* remotePeerAddress, const char* remotePeerPublicKey,
                          uint16_t remotePeerPort) {
    struct wireguardif_init_data wg;
    struct wireguardif_peer peer;

    ip_addr_t ipaddr = IPADDR4_INIT(static_cast<uint32_t>(localIP));
    ip_addr_t netmask = IPADDR4_INIT_BYTES(255, 255, 255, 255);
    ip_addr_t gateway = IPADDR4_INIT_BYTES(0, 0, 0, 0);

    assert(privateKey != NULL);
    assert(remotePeerAddress != NULL);
    assert(remotePeerPublicKey != NULL);
    assert(remotePeerPort != 0);

    wg.private_key = privateKey;
    wg.listen_port = remotePeerPort;
    wg.bind_netif = NULL;

    wireguardif_peer_init(&peer);

    // Resolve endpoint
    bool success_get_endpoint_ip = false;
    for (int retry = 0; retry < 5; retry++) {
        ip_addr_t endpoint_ip = IPADDR4_INIT_BYTES(0, 0, 0, 0);
        struct addrinfo *res = NULL;
        struct addrinfo hint;
        memset(&hint, 0, sizeof(hint));
        memset(&endpoint_ip, 0, sizeof(endpoint_ip));
        if (lwip_getaddrinfo(remotePeerAddress, NULL, &hint, &res) != 0) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }
        success_get_endpoint_ip = true;
        struct in_addr addr4 = ((struct sockaddr_in *)(res->ai_addr))->sin_addr;
        inet_addr_to_ip4addr(ip_2_ip4(&endpoint_ip), &addr4);
        lwip_freeaddrinfo(res);

        peer.endpoint_ip = endpoint_ip;
        log_i(TAG "%s is %d.%d.%d.%d",
              remotePeerAddress,
              (endpoint_ip.u_addr.ip4.addr >> 0) & 0xff,
              (endpoint_ip.u_addr.ip4.addr >> 8) & 0xff,
              (endpoint_ip.u_addr.ip4.addr >> 16) & 0xff,
              (endpoint_ip.u_addr.ip4.addr >> 24) & 0xff);
        break;
    }
    if (!success_get_endpoint_ip) {
        log_e(TAG "failed to resolve endpoint");
        return false;
    }

    // Register netif
    wg_netif_psk = netif_add(&wg_netif_struct_psk, ip_2_ip4(&ipaddr), ip_2_ip4(&netmask),
                             ip_2_ip4(&gateway), &wg, &wireguardif_init, &ip_input);
    if (wg_netif_psk == nullptr) {
        log_e(TAG "failed to initialize WG netif");
        return false;
    }
    netif_set_up(wg_netif_psk);
    wg_netif_psk->mtu = WG_MTU;

    peer.public_key = remotePeerPublicKey;
    peer.preshared_key = _has_psk ? _psk : NULL;

    // Allow all IPs
    {
        ip_addr_t allowed_ip = IPADDR4_INIT_BYTES(0, 0, 0, 0);
        peer.allowed_ip = allowed_ip;
        ip_addr_t allowed_mask = IPADDR4_INIT_BYTES(0, 0, 0, 0);
        peer.allowed_mask = allowed_mask;
    }

    peer.endport_port = remotePeerPort;
    peer.keep_alive = WG_KEEPALIVE;

    wireguard_platform_init();
    wireguardif_add_peer(wg_netif_psk, &peer, &wireguard_peer_index_psk);
    if ((wireguard_peer_index_psk != WIREGUARDIF_INVALID_INDEX) && !ip_addr_isany(&peer.endpoint_ip)) {
        log_i(TAG "connecting wireguard...");
        wireguardif_connect(wg_netif_psk, wireguard_peer_index_psk);
        previous_default_netif_psk = netif_default;
        netif_set_default(wg_netif_psk);
    }

    _is_initialized = true;
    return true;
}

void WireGuardPSK::end() {
    if (!_is_initialized) return;

    netif_set_default(previous_default_netif_psk);
    previous_default_netif_psk = nullptr;
    wireguardif_disconnect(wg_netif_psk, wireguard_peer_index_psk);
    wireguardif_remove_peer(wg_netif_psk, wireguard_peer_index_psk);
    wireguard_peer_index_psk = WIREGUARDIF_INVALID_INDEX;
    wireguardif_shutdown(wg_netif_psk);
    netif_remove(wg_netif_psk);
    wg_netif_psk = nullptr;

    _is_initialized = false;
}
