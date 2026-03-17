#pragma once
#include <stdint.h>

namespace wg {

enum State : uint8_t {
    STATE_DISCONNECTED = 0,
    STATE_CONNECTING_WIFI,
    STATE_SYNCING_NTP,
    STATE_CONNECTING_WG,
    STATE_CONNECTED,
    STATE_ERROR
};

struct Stats {
    State    state;
    char     localIP[20];
    char     publicIP[48];
    char     endpoint[48];
    char     lastHandshake[24];
    uint32_t bytesTx;
    uint32_t bytesRx;
    uint32_t uptimeMs;
    int32_t  latencyMs;       // -1 = no data
    uint32_t wifiRetries;
    uint32_t wgRetries;
    uint32_t freeHeap;
    int8_t   rssi;
};

void init();
void update();

const Stats& getStats();
State        getState();

void connect();
void disconnect();
void toggleConnection();
bool isConnected();

void refreshPublicIP();
void testVPNAccess();

// Test results
struct TestResult {
    bool     valid;
    bool     success;
    uint32_t responseTimeMs;
    char     detail[64];
};
const TestResult& getTestResult();

} // namespace wg
