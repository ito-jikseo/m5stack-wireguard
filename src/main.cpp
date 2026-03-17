#include <M5Unified.h>
#include "config.h"
#include "wg_client.h"
#include "ui.h"

void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);
    Serial.begin(115200);

    Serial.println("[INIT] WireGuard VPN Client for M5Stack Core2");
    Serial.printf("[INIT] Free heap: %d bytes\n", ESP.getFreeHeap());

    // Initialize UI (must be before wg::init so display is ready)
    ui::init();

    // Initialize WireGuard client
    wg::init();

    // Auto-connect on boot
    wg::connect();

    Serial.println("[INIT] Ready - auto-connecting...");
}

void loop() {
    M5.update();

    // === WireGuard state machine ===
    wg::update();

    // === Button handling ===
    ui::Screen scr = ui::getScreen();

    if (M5.BtnA.wasPressed()) {
        switch (scr) {
            case ui::SCREEN_STATUS:
                wg::toggleConnection();
                break;
            case ui::SCREEN_CONFIG:
            case ui::SCREEN_TEST:
                ui::setScreen(ui::SCREEN_STATUS);
                break;
        }
        ui::setDirty();
    }

    if (M5.BtnB.wasPressed()) {
        switch (scr) {
            case ui::SCREEN_STATUS:
                wg::refreshPublicIP();
                break;
            case ui::SCREEN_CONFIG:
            case ui::SCREEN_TEST:
                wg::testVPNAccess();
                ui::setScreen(ui::SCREEN_TEST);
                break;
        }
        ui::setDirty();
    }

    if (M5.BtnC.wasPressed()) {
        if (scr == ui::SCREEN_STATUS) {
            ui::setScreen(ui::SCREEN_CONFIG);
        }
        ui::setDirty();
    }

    // === UI update ===
    ui::update();

    delay(5);
}
