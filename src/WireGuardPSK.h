#pragma once
#include <WireGuard-ESP32.h>
#include <IPAddress.h>

// Extended WireGuard class with PresharedKey support
class WireGuardPSK {
private:
    bool _is_initialized = false;
    uint8_t _psk[32];
    bool _has_psk = false;

public:
    // Set preshared key (base64 encoded) before calling begin()
    void setPresharedKey(const char* presharedKeyBase64);

    bool begin(const IPAddress& localIP, const char* privateKey,
               const char* remotePeerAddress, const char* remotePeerPublicKey,
               uint16_t remotePeerPort);

    void end();
    bool is_initialized() const { return _is_initialized; }
};
