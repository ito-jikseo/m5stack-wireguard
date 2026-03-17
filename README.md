# WireGuard VPN Client for M5Stack Core2

A WireGuard VPN client for the M5Stack Core2 (ESP32) with a retro terminal-style UI.

![M5Stack Core2](https://static-cdn.m5stack.com/resource/docs/products/core/core2_v1.1/core2_v1.1_01.webp)

## Features

- **Full WireGuard tunnel** with PresharedKey support
- **Auto-connect on boot**: WiFi → NTP sync → WireGuard handshake
- **Retro terminal UI** (green-on-black) with double-buffered rendering
- **Status dashboard**: tunnel IP, public IP, endpoint, latency, RSSI, uptime
- **Public IP verification** via external service to confirm VPN routing
- **VPN access test**: HTTP GET to internal VPN resource with response time
- **Auto-reconnect**: WiFi retry (30s) and WireGuard retry (60s)
- **Configurable**: keepalive, MTU, ping interval, NTP timezone
- **Heap monitoring**: free RAM displayed in header

## Hardware

- M5Stack Core2 (ESP32, ILI9342C 320x240, 8MB PSRAM, 16MB Flash)
- 3 hardware buttons: Connect/Disconnect, Refresh IP, Show Config

## Button Controls

| Screen | BtnA | BtnB | BtnC |
|--------|------|------|------|
| Status | Connect / Disconnect | Refresh Public IP | Show Config |
| Config | Back | Test VPN | - |
| Test | Back | Re-test | - |

## Setup

### 1. Clone and configure

```bash
git clone https://github.com/YOUR_USER/m5stack-wireguard.git
cd m5stack-wireguard
cp src/config.h.example src/config.h
```

Edit `src/config.h` with your credentials:

```c
#define WIFI_SSID           "your-ssid"
#define WIFI_PASSWORD       "your-password"

#define WG_LOCAL_IP         "10.0.0.2"
#define WG_PRIVATE_KEY      "your_private_key_base64="
#define WG_PEER_PUBLIC_KEY  "server_public_key_base64="
#define WG_PRESHARED_KEY    "preshared_key_base64="
#define WG_PEER_ENDPOINT    "vpn.example.com"
#define WG_PEER_PORT        51820
```

### 2. Generate WireGuard keys

```bash
# Install WireGuard tools
brew install wireguard-tools    # macOS
sudo apt install wireguard      # Linux

# Generate client key pair
wg genkey | tee privatekey | wg pubkey > publickey

# Generate preshared key
wg genpsk > presharedkey
```

### 3. Server-side config

Add this peer to your WireGuard server (`/etc/wireguard/wg0.conf`):

```ini
[Peer]
PublicKey = <contents of publickey>
PresharedKey = <contents of presharedkey>
AllowedIPs = 10.0.0.2/32
```

### 4. Build and flash

```bash
# Build
pio run

# Flash (adjust port as needed)
pio run -t upload

# Monitor serial output
pio device monitor
```

## Dependencies

| Library | Version | Purpose |
|---------|---------|---------|
| [M5Unified](https://github.com/m5stack/M5Unified) | ^0.2.2 | M5Stack hardware abstraction |
| [M5GFX](https://github.com/m5stack/M5GFX) | ^0.2.19 | Graphics / display |
| [WireGuard-ESP32](https://github.com/felipedadison/WireGuard-ESP32) | ^0.2.0 | WireGuard protocol (patched for IDF >= 4.1) |
| [ESP32Ping](https://github.com/marian-craciunescu/ESP32Ping) | ^1.7 | ICMP ping for latency |

## Project Structure

```
src/
  config.h.example    # Template config (safe to commit)
  config.h            # Your config with real keys (gitignored)
  main.cpp            # Setup, loop, button handling
  wg_client.h/cpp     # WiFi, NTP, WireGuard state machine
  WireGuardPSK.h/cpp  # WireGuard wrapper with PresharedKey support
  ui.h/cpp            # Terminal-style M5GFX display
```

## Notes

- WireGuard requires accurate time — NTP sync happens before tunnel setup
- The library replaces the ESP32 default route, so all traffic goes through VPN
- DNS inside the tunnel is set via `WiFi.config()` (WireGuard-ESP32 doesn't handle DNS natively)
- PresharedKey support is implemented via a local wrapper class since the upstream library doesn't expose it
- RAM usage: ~50KB, monitor with heap display in the UI header

## License

MIT
