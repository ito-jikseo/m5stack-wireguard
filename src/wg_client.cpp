#include "wg_client.h"
#include "config.h"
#include <M5Unified.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include "WireGuardPSK.h"
#include <ESP32Ping.h>

namespace wg {

// --- Internal state ---
static Stats       s_stats       = {};
static TestResult  s_testResult  = {};
static WireGuardPSK s_wg;
static bool        s_wgStarted   = false;
static uint32_t    s_connectStartMs = 0;
static uint32_t    s_lastPingMs     = 0;
static uint32_t    s_lastRetryMs    = 0;
static bool        s_shouldConnect  = false;
static bool        s_ipRefreshPending = false;
static bool        s_testPending     = false;

// --- Forward declarations ---
static bool connectWiFi();
static bool syncNTP();
static bool startWireGuard();
static void stopWireGuard();
static void updatePing();
static void doPublicIPFetch();
static void doVPNTest();

// --- Public API ---

void init() {
    memset(&s_stats, 0, sizeof(s_stats));
    memset(&s_testResult, 0, sizeof(s_testResult));
    s_stats.state = STATE_DISCONNECTED;
    s_stats.latencyMs = -1;
    snprintf(s_stats.endpoint, sizeof(s_stats.endpoint), "%s:%d", WG_PEER_ENDPOINT, WG_PEER_PORT);
    strncpy(s_stats.localIP, WG_LOCAL_IP, sizeof(s_stats.localIP) - 1);
    strcpy(s_stats.publicIP, "---");
    strcpy(s_stats.lastHandshake, "---");
}

void update() {
    uint32_t now = millis();
    s_stats.freeHeap = ESP.getFreeHeap();
    s_stats.rssi = WiFi.RSSI();

    switch (s_stats.state) {
        case STATE_DISCONNECTED:
            if (s_shouldConnect) {
                s_stats.state = STATE_CONNECTING_WIFI;
                s_stats.wifiRetries = 0;
                s_stats.wgRetries = 0;
                s_connectStartMs = now;
                Serial.println("[WG] Starting connection sequence...");
            }
            break;

        case STATE_CONNECTING_WIFI:
            if (WiFi.status() == WL_CONNECTED) {
                Serial.println("[WG] WiFi connected");
                s_stats.state = STATE_SYNCING_NTP;
            } else if (now - s_connectStartMs > 15000) {
                // WiFi timeout
                s_stats.wifiRetries++;
                Serial.printf("[WG] WiFi timeout, retry #%d\n", s_stats.wifiRetries);
                WiFi.disconnect();
                delay(500);
                if (!connectWiFi()) {
                    s_stats.state = STATE_ERROR;
                    s_lastRetryMs = now;
                } else {
                    s_connectStartMs = now;
                }
            }
            break;

        case STATE_SYNCING_NTP: {
            struct tm timeinfo;
            if (getLocalTime(&timeinfo, 0)) {
                if (timeinfo.tm_year > 100) { // year > 2000
                    Serial.println("[WG] NTP synced");
                    s_stats.state = STATE_CONNECTING_WG;
                }
            }
            if (now - s_connectStartMs > 30000) {
                Serial.println("[WG] NTP timeout");
                s_stats.state = STATE_ERROR;
                s_lastRetryMs = now;
            }
            break;
        }

        case STATE_CONNECTING_WG:
            if (!s_wgStarted) {
                if (startWireGuard()) {
                    s_wgStarted = true;
                    s_stats.state = STATE_CONNECTED;
                    s_stats.uptimeMs = 0;
                    s_connectStartMs = now;
                    s_lastPingMs = 0;
                    Serial.println("[WG] Tunnel UP");
                    // Auto-fetch public IP on connect
                    s_ipRefreshPending = true;
                } else {
                    s_stats.wgRetries++;
                    Serial.printf("[WG] WireGuard start failed, retry #%d\n", s_stats.wgRetries);
                    s_stats.state = STATE_ERROR;
                    s_lastRetryMs = now;
                }
            }
            break;

        case STATE_CONNECTED:
            s_stats.uptimeMs = now - s_connectStartMs;

            // Check WiFi still connected
            if (WiFi.status() != WL_CONNECTED) {
                Serial.println("[WG] WiFi lost!");
                stopWireGuard();
                s_stats.state = STATE_CONNECTING_WIFI;
                s_connectStartMs = now;
                s_stats.wifiRetries++;
                connectWiFi();
                break;
            }

            // Periodic ping
            if (now - s_lastPingMs >= PING_INTERVAL_MS) {
                s_lastPingMs = now;
                updatePing();
            }

            // Pending tasks
            if (s_ipRefreshPending) {
                s_ipRefreshPending = false;
                doPublicIPFetch();
            }
            if (s_testPending) {
                s_testPending = false;
                doVPNTest();
            }
            break;

        case STATE_ERROR:
            if (s_shouldConnect && (now - s_lastRetryMs >= WG_RETRY_MS)) {
                Serial.println("[WG] Retrying connection...");
                s_stats.state = STATE_CONNECTING_WIFI;
                s_connectStartMs = now;
                if (WiFi.status() != WL_CONNECTED) {
                    connectWiFi();
                }
            }
            break;
    }

    // Update handshake time display
    if (s_wgStarted && s_stats.state == STATE_CONNECTED) {
        time_t now_t;
        time(&now_t);
        struct tm* t = localtime(&now_t);
        if (t && t->tm_year > 100) {
            snprintf(s_stats.lastHandshake, sizeof(s_stats.lastHandshake),
                     "%02d:%02d:%02d", t->tm_hour, t->tm_min, t->tm_sec);
        }
    }
}

const Stats& getStats() { return s_stats; }
State getState() { return s_stats.state; }

void connect() {
    if (s_stats.state == STATE_DISCONNECTED || s_stats.state == STATE_ERROR) {
        s_shouldConnect = true;
        s_stats.state = STATE_CONNECTING_WIFI;
        s_connectStartMs = millis();
        connectWiFi();
        syncNTP();
    }
}

void disconnect() {
    s_shouldConnect = false;
    stopWireGuard();
    WiFi.disconnect();
    s_stats.state = STATE_DISCONNECTED;
    s_stats.latencyMs = -1;
    s_stats.uptimeMs = 0;
    strcpy(s_stats.publicIP, "---");
    strcpy(s_stats.lastHandshake, "---");
    Serial.println("[WG] Disconnected");
}

void toggleConnection() {
    if (s_stats.state == STATE_DISCONNECTED || s_stats.state == STATE_ERROR) {
        connect();
    } else {
        disconnect();
    }
}

bool isConnected() {
    return s_stats.state == STATE_CONNECTED;
}

void refreshPublicIP() {
    if (s_stats.state == STATE_CONNECTED) {
        s_ipRefreshPending = true;
    }
}

void testVPNAccess() {
    if (s_stats.state == STATE_CONNECTED) {
        s_testPending = true;
    }
}

const TestResult& getTestResult() { return s_testResult; }

// --- Internal implementation ---

static bool connectWiFi() {
    Serial.printf("[WG] Connecting to WiFi: %s\n", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    return true; // Non-blocking, status checked in update()
}

static bool syncNTP() {
    Serial.println("[WG] Configuring NTP...");
    configTime(NTP_GMT_OFFSET, NTP_DAYLIGHT_OFFSET, NTP_SERVER);
    return true; // Non-blocking
}

static bool startWireGuard() {
    IPAddress localIP;
    localIP.fromString(WG_LOCAL_IP);

    Serial.println("[WG] Starting WireGuard tunnel...");
    s_wg.setPresharedKey(WG_PRESHARED_KEY);
    bool ok = s_wg.begin(
        localIP,
        WG_PRIVATE_KEY,
        WG_PEER_ENDPOINT,
        WG_PEER_PUBLIC_KEY,
        WG_PEER_PORT
    );

    if (ok) {
        // Configure DNS
        IPAddress dns;
        dns.fromString(WG_DNS);
        // Set DNS via WiFi config (WireGuard doesn't handle DNS natively)
        WiFi.config(WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(), dns);
    }

    return ok;
}

static void stopWireGuard() {
    if (s_wgStarted) {
        s_wg.end();
        s_wgStarted = false;
        Serial.println("[WG] Tunnel DOWN");
    }
}

static void updatePing() {
    IPAddress target;
    target.fromString(WG_PEER_ENDPOINT);

    if (Ping.ping(target, 1)) {
        s_stats.latencyMs = (int32_t)Ping.averageTime();
    } else {
        s_stats.latencyMs = -1;
    }
}

static void doPublicIPFetch() {
    Serial.println("[WG] Fetching public IP...");
    HTTPClient http;
    http.setTimeout(5000);
    http.begin(IP_CHECK_URL);
    int code = http.GET();
    if (code == 200) {
        String ip = http.getString();
        ip.trim();
        strncpy(s_stats.publicIP, ip.c_str(), sizeof(s_stats.publicIP) - 1);
        s_stats.publicIP[sizeof(s_stats.publicIP) - 1] = '\0';
        Serial.printf("[WG] Public IP: %s\n", s_stats.publicIP);
    } else {
        strcpy(s_stats.publicIP, "fetch failed");
        Serial.printf("[WG] Public IP fetch failed: %d\n", code);
    }
    http.end();
}

static void doVPNTest() {
    Serial.println("[WG] Testing VPN access...");
    memset(&s_testResult, 0, sizeof(s_testResult));
    s_testResult.valid = true;

    HTTPClient http;
    http.setTimeout(5000);
    http.begin(VPN_TEST_URL);

    uint32_t start = millis();
    int code = http.GET();
    s_testResult.responseTimeMs = millis() - start;

    if (code > 0) {
        s_testResult.success = (code == 200);
        snprintf(s_testResult.detail, sizeof(s_testResult.detail),
                 "HTTP %d (%dms)", code, s_testResult.responseTimeMs);
    } else {
        s_testResult.success = false;
        snprintf(s_testResult.detail, sizeof(s_testResult.detail),
                 "Error: %s", http.errorToString(code).c_str());
    }
    http.end();

    Serial.printf("[WG] Test: %s - %s\n",
                  s_testResult.success ? "OK" : "FAIL",
                  s_testResult.detail);
}

} // namespace wg
