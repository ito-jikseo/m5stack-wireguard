#include "ui.h"
#include "wg_client.h"
#include "config.h"
#include <M5Unified.h>
#include <M5GFX.h>

namespace ui {

// --- Colors ---
static constexpr uint32_t COL_BG        = 0x000000;
static constexpr uint32_t COL_GREEN     = 0x00FF41;
static constexpr uint32_t COL_DIM_GREEN = 0x006620;
static constexpr uint32_t COL_RED       = 0xFF0040;
static constexpr uint32_t COL_YELLOW    = 0xFFD700;
static constexpr uint32_t COL_CYAN      = 0x00E5FF;
static constexpr uint32_t COL_WHITE     = 0xCCCCCC;
static constexpr uint32_t COL_DARK      = 0x222222;

// --- Layout ---
static constexpr int SCREEN_W = 320;
static constexpr int SCREEN_H = 240;
static constexpr int HEADER_H = 24;
static constexpr int FOOTER_H = 20;
static constexpr int LINE_H   = 16;
static constexpr int PAD_X    = 6;
static constexpr int BODY_Y   = HEADER_H + 4;

// --- State ---
static Screen    s_screen    = SCREEN_STATUS;
static bool      s_dirty     = true;
static uint32_t  s_lastDrawMs = 0;
static wg::State s_lastState  = wg::STATE_DISCONNECTED;

// --- Sprite for double buffering ---
static M5Canvas  s_canvas(&M5.Display);

// --- Helpers ---

static uint32_t stateColor(wg::State st) {
    switch (st) {
        case wg::STATE_CONNECTED:      return COL_GREEN;
        case wg::STATE_CONNECTING_WIFI:
        case wg::STATE_SYNCING_NTP:
        case wg::STATE_CONNECTING_WG:  return COL_YELLOW;
        case wg::STATE_ERROR:          return COL_RED;
        default:                       return COL_DIM_GREEN;
    }
}

static const char* stateText(wg::State st) {
    switch (st) {
        case wg::STATE_DISCONNECTED:    return "DISCONNECTED";
        case wg::STATE_CONNECTING_WIFI: return "CONNECTING WIFI...";
        case wg::STATE_SYNCING_NTP:     return "SYNCING NTP...";
        case wg::STATE_CONNECTING_WG:   return "STARTING WIREGUARD...";
        case wg::STATE_CONNECTED:       return "CONNECTED";
        case wg::STATE_ERROR:           return "ERROR - RETRYING";
        default:                        return "UNKNOWN";
    }
}

static void drawHeader() {
    s_canvas.fillRect(0, 0, SCREEN_W, HEADER_H, s_canvas.color565(0x11, 0x11, 0x11));
    s_canvas.setTextColor(s_canvas.color565(0x00, 0xFF, 0x41));
    s_canvas.setTextSize(1);
    s_canvas.setCursor(PAD_X, 5);
    s_canvas.print("WireGuard VPN Client");

    // Free heap on right
    s_canvas.setCursor(SCREEN_W - 90, 5);
    s_canvas.setTextColor(s_canvas.color565(0x66, 0x66, 0x66));
    s_canvas.printf("%dKB free", wg::getStats().freeHeap / 1024);
}

static void drawFooter() {
    int y = SCREEN_H - FOOTER_H;
    s_canvas.fillRect(0, y, SCREEN_W, FOOTER_H, s_canvas.color565(0x11, 0x11, 0x11));
    s_canvas.setTextSize(1);
    s_canvas.setTextColor(s_canvas.color565(0x88, 0x88, 0x88));

    const char* btnA;
    const char* btnB;
    const char* btnC;

    switch (s_screen) {
        case SCREEN_STATUS:
            btnA = wg::isConnected() ? "[A]Disconnect" : "[A]Connect";
            btnB = "[B]Refresh IP";
            btnC = "[C]Config";
            break;
        case SCREEN_CONFIG:
            btnA = "[A]Back";
            btnB = "[B]Test VPN";
            btnC = "[C]---";
            break;
        case SCREEN_TEST:
            btnA = "[A]Back";
            btnB = "[B]Re-test";
            btnC = "[C]---";
            break;
        default:
            btnA = btnB = btnC = "";
    }

    int thirdW = SCREEN_W / 3;
    s_canvas.setCursor(PAD_X, y + 4);
    s_canvas.print(btnA);
    s_canvas.setCursor(thirdW + PAD_X, y + 4);
    s_canvas.print(btnB);
    s_canvas.setCursor(2 * thirdW + PAD_X, y + 4);
    s_canvas.print(btnC);
}

static void drawKeyValue(int y, const char* key, const char* value, uint32_t valColor = COL_WHITE) {
    s_canvas.setTextColor(s_canvas.color565(
        (COL_DIM_GREEN >> 16) & 0xFF,
        (COL_DIM_GREEN >> 8) & 0xFF,
        COL_DIM_GREEN & 0xFF));
    s_canvas.setCursor(PAD_X, y);
    s_canvas.print(key);

    s_canvas.setTextColor(s_canvas.color565(
        (valColor >> 16) & 0xFF,
        (valColor >> 8) & 0xFF,
        valColor & 0xFF));
    s_canvas.setCursor(120, y);
    s_canvas.print(value);
}

static void drawStatusScreen() {
    const auto& st = wg::getStats();
    int y = BODY_Y;

    // Status line with colored indicator
    uint32_t sc = stateColor(st.state);
    // Draw status dot
    s_canvas.fillCircle(PAD_X + 4, y + 4, 4,
        s_canvas.color565((sc >> 16) & 0xFF, (sc >> 8) & 0xFF, sc & 0xFF));
    s_canvas.setTextColor(s_canvas.color565((sc >> 16) & 0xFF, (sc >> 8) & 0xFF, sc & 0xFF));
    s_canvas.setCursor(PAD_X + 14, y);
    s_canvas.printf("STATUS: %s", stateText(st.state));
    y += LINE_H + 4;

    // Separator
    s_canvas.drawFastHLine(PAD_X, y, SCREEN_W - 2 * PAD_X,
        s_canvas.color565(0x00, 0x33, 0x00));
    y += 6;

    // Info rows
    drawKeyValue(y, "Tunnel IP:", st.localIP, COL_GREEN);
    y += LINE_H;

    drawKeyValue(y, "Public IP:", st.publicIP, COL_CYAN);
    y += LINE_H;

    drawKeyValue(y, "Endpoint:", st.endpoint, COL_WHITE);
    y += LINE_H;

    drawKeyValue(y, "Handshake:", st.lastHandshake, COL_WHITE);
    y += LINE_H;

    // Latency
    char latBuf[24];
    if (st.latencyMs >= 0) {
        snprintf(latBuf, sizeof(latBuf), "%dms", st.latencyMs);
    } else {
        strcpy(latBuf, "---");
    }
    uint32_t latCol = COL_GREEN;
    if (st.latencyMs > 200) latCol = COL_YELLOW;
    if (st.latencyMs > 500 || st.latencyMs < 0) latCol = COL_RED;
    drawKeyValue(y, "Latency:", latBuf, latCol);
    y += LINE_H;

    // RSSI
    char rssiBuf[16];
    snprintf(rssiBuf, sizeof(rssiBuf), "%ddBm", st.rssi);
    uint32_t rssiCol = COL_GREEN;
    if (st.rssi < -70) rssiCol = COL_YELLOW;
    if (st.rssi < -85) rssiCol = COL_RED;
    drawKeyValue(y, "WiFi RSSI:", rssiBuf, rssiCol);
    y += LINE_H;

    // Uptime
    char uptBuf[24];
    uint32_t secs = st.uptimeMs / 1000;
    uint32_t mins = secs / 60;
    uint32_t hrs  = mins / 60;
    snprintf(uptBuf, sizeof(uptBuf), "%02d:%02d:%02d", hrs, mins % 60, secs % 60);
    drawKeyValue(y, "Uptime:", uptBuf, COL_GREEN);
    y += LINE_H;

    // Retries (if any)
    if (st.wifiRetries > 0 || st.wgRetries > 0) {
        char retBuf[32];
        snprintf(retBuf, sizeof(retBuf), "WiFi:%d WG:%d", st.wifiRetries, st.wgRetries);
        drawKeyValue(y, "Retries:", retBuf, COL_YELLOW);
    }
}

static void drawConfigScreen() {
    int y = BODY_Y;

    s_canvas.setTextColor(s_canvas.color565(0x00, 0xFF, 0x41));
    s_canvas.setCursor(PAD_X, y);
    s_canvas.print("== CONFIGURATION ==");
    y += LINE_H + 4;

    drawKeyValue(y, "WiFi SSID:", WIFI_SSID, COL_WHITE);
    y += LINE_H;

    drawKeyValue(y, "Tunnel IP:", WG_LOCAL_IP, COL_GREEN);
    y += LINE_H;

    char ep[48];
    snprintf(ep, sizeof(ep), "%s:%d", WG_PEER_ENDPOINT, WG_PEER_PORT);
    drawKeyValue(y, "Endpoint:", ep, COL_WHITE);
    y += LINE_H;

    // Censored private key
    char keyBuf[32];
    const char* pk = WG_PRIVATE_KEY;
    size_t len = strlen(pk);
    if (len > 8) {
        snprintf(keyBuf, sizeof(keyBuf), "%c%c%c%c...%c%c%c%c",
                 pk[0], pk[1], pk[2], pk[3],
                 pk[len-4], pk[len-3], pk[len-2], pk[len-1]);
    } else {
        strcpy(keyBuf, "****");
    }
    drawKeyValue(y, "Priv Key:", keyBuf, COL_RED);
    y += LINE_H;

    // Show first/last 4 chars of public key
    const char* pubk = WG_PEER_PUBLIC_KEY;
    size_t plen = strlen(pubk);
    char pubBuf[32];
    if (plen > 8) {
        snprintf(pubBuf, sizeof(pubBuf), "%c%c%c%c...%c%c%c%c",
                 pubk[0], pubk[1], pubk[2], pubk[3],
                 pubk[plen-4], pubk[plen-3], pubk[plen-2], pubk[plen-1]);
    } else {
        strcpy(pubBuf, "****");
    }
    drawKeyValue(y, "Peer Key:", pubBuf, COL_CYAN);
    y += LINE_H;

    drawKeyValue(y, "PSK:", "enabled", COL_GREEN);
    y += LINE_H;

    drawKeyValue(y, "Allowed IPs:", WG_ALLOWED_IPS, COL_WHITE);
    y += LINE_H;

    drawKeyValue(y, "DNS:", WG_DNS, COL_WHITE);
    y += LINE_H;

    drawKeyValue(y, "NTP Server:", NTP_SERVER, COL_WHITE);
    y += LINE_H;

    // Free heap
    char heapBuf[24];
    snprintf(heapBuf, sizeof(heapBuf), "%d bytes", ESP.getFreeHeap());
    drawKeyValue(y, "Free Heap:", heapBuf, COL_YELLOW);
}

static void drawTestScreen() {
    int y = BODY_Y;

    s_canvas.setTextColor(s_canvas.color565(0x00, 0xFF, 0x41));
    s_canvas.setCursor(PAD_X, y);
    s_canvas.print("== VPN ACCESS TEST ==");
    y += LINE_H + 4;

    drawKeyValue(y, "Target:", VPN_TEST_URL, COL_WHITE);
    y += LINE_H + 4;

    const auto& tr = wg::getTestResult();
    if (!tr.valid) {
        drawKeyValue(y, "Result:", "No test run yet", COL_DIM_GREEN);
    } else {
        uint32_t col = tr.success ? COL_GREEN : COL_RED;
        drawKeyValue(y, "Result:", tr.success ? "OK" : "FAIL", col);
        y += LINE_H;

        char timeBuf[24];
        snprintf(timeBuf, sizeof(timeBuf), "%dms", tr.responseTimeMs);
        drawKeyValue(y, "Response:", timeBuf, COL_WHITE);
        y += LINE_H;

        drawKeyValue(y, "Detail:", tr.detail, COL_WHITE);
    }
}

// --- Public API ---

void init() {
    M5.Display.setBrightness(SCREEN_BRIGHTNESS);
    s_canvas.createSprite(SCREEN_W, SCREEN_H);
    s_canvas.setTextSize(1);
    s_dirty = true;
}

void update() {
    uint32_t now = millis();

    // Check if state changed
    wg::State curState = wg::getState();
    if (curState != s_lastState) {
        s_lastState = curState;
        s_dirty = true;
    }

    // Redraw every 500ms or when dirty
    if (!s_dirty && (now - s_lastDrawMs < 500)) return;
    s_lastDrawMs = now;
    s_dirty = false;

    // Clear
    s_canvas.fillSprite(s_canvas.color565(0, 0, 0));

    drawHeader();

    switch (s_screen) {
        case SCREEN_STATUS: drawStatusScreen(); break;
        case SCREEN_CONFIG: drawConfigScreen(); break;
        case SCREEN_TEST:   drawTestScreen();   break;
    }

    drawFooter();

    // Push to display
    s_canvas.pushSprite(0, 0);
}

void setScreen(Screen scr) {
    if (s_screen != scr) {
        s_screen = scr;
        s_dirty = true;
    }
}

Screen getScreen() { return s_screen; }

void setDirty() { s_dirty = true; }

} // namespace ui
