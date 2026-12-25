#include <Arduino.h>
#include <WiFi.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <ping/ping_sock.h>

namespace {
constexpr uint8_t kRouterMac[] = {RUVIEW_ROUTER_MAC_BYTES};
constexpr char kSsid[] = RUVIEW_WIFI_SSID;
constexpr uint8_t kChannel = 2;
constexpr uint32_t kMagic = 0xc5110001;
constexpr size_t kIqBytes = 128;
constexpr char kHex[] = "0123456789abcdef";

struct CsiFrame {
    uint32_t magic;
    uint8_t node;
    uint8_t antennas;
    uint16_t subcarriers;
    uint32_t frequencyMhz;
    uint32_t sequence;
    int8_t rssi;
    int8_t noiseFloor;
    uint8_t format;
    uint8_t flags;
    uint8_t iq[kIqBytes];
};

static_assert(offsetof(CsiFrame, iq) == 20, "RuView ADR-018 header size");
static_assert(sizeof(CsiFrame) == 20 + kIqBytes, "RuView ADR-018 frame size");

QueueHandle_t frames;
uint32_t sequence = 0;
uint32_t lastSampleUs = 0;

void onCsi(void *, wifi_csi_info_t *info) {
    if (!info || !info->buf || info->len < kIqBytes ||
        info->rx_ctrl.channel != kChannel ||
        memcmp(info->mac, kRouterMac, sizeof(kRouterMac)) != 0) {
        return;
    }

    const uint32_t now = micros();
    if (now - lastSampleUs < 20000) {
        return;
    }
    lastSampleUs = now;

    CsiFrame frame{};
    frame.magic = kMagic;
    frame.node = 1;
    frame.antennas = 1;
    frame.subcarriers = kIqBytes / 2;
    frame.frequencyMhz = 2412 + (kChannel - 1) * 5;
    frame.sequence = sequence++;
    frame.rssi = info->rx_ctrl.rssi;
    frame.noiseFloor = info->rx_ctrl.noise_floor;
    frame.flags = info->rx_ctrl.cwb ? 1 : 0;
    memcpy(frame.iq, info->buf, sizeof(frame.iq));
    if (info->first_word_invalid) {
        memset(frame.iq, 0, 4);
    }
    xQueueSend(frames, &frame, 0);
}

void require(esp_err_t result, const char *operation) {
    if (result != ESP_OK) {
        Serial.printf("ERROR %s: %s\n", operation, esp_err_to_name(result));
        Serial.flush();
        while (true) {
            delay(1000);
        }
    }
}

void connectToRouter() {
    char password[65]{};
    for (;;) {
        Serial.println("RUVIEW-CLASSIC WIFI PROFILE NEEDED");
        const uint32_t started = millis();
        while (!Serial.available() && millis() - started < 2000) {
            delay(20);
        }
        if (Serial.read() != 'W') {
            continue;
        }
        uint8_t length = 0;
        if (Serial.readBytes(&length, 1) == 1 && length >= 8 && length <= 64 &&
            Serial.readBytes(password, length) == length) {
            password[length] = '\0';
            break;
        }
        memset(password, 0, sizeof(password));
    }
    WiFi.begin(kSsid, password, kChannel, kRouterMac);
    memset(password, 0, sizeof(password));
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
        delay(100);
    }
    require(WiFi.status() == WL_CONNECTED ? ESP_OK : ESP_FAIL, "connect to router");
    Serial.println("READY Wi-Fi connected");
}

void pingRouter() {
    esp_netif_ip_info_t address{};
    require(esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"), &address),
            "read router address");
    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    config.target_addr.type = ESP_IPADDR_TYPE_V4;
    config.target_addr.u_addr.ip4.addr = address.gw.addr;
    config.count = ESP_PING_COUNT_INFINITE;
    config.interval_ms = 50;
    config.timeout_ms = 150;
    config.data_size = 8;
    esp_ping_callbacks_t callbacks{};
    esp_ping_handle_t session = nullptr;
    require(esp_ping_new_session(&config, &callbacks, &session), "create gateway ping session");
    require(esp_ping_start(session), "start gateway pings");
}
}

void setup() {
    Serial.begin(115200);
    Serial.setTimeout(1000);
    frames = xQueueCreate(16, sizeof(CsiFrame));
    WiFi.persistent(false);
    if (!frames || !WiFi.mode(WIFI_STA)) {
        Serial.println("ERROR starting CSI queue or Wi-Fi");
        while (true) {
            delay(1000);
        }
    }
    require(esp_wifi_set_storage(WIFI_STORAGE_RAM), "use temporary Wi-Fi settings");
    connectToRouter();
    require(esp_wifi_set_ps(WIFI_PS_NONE), "disable power save");

    wifi_csi_config_t config{};
    config.lltf_en = true;
    config.ltf_merge_en = true;
    config.channel_filter_en = true;
    config.manu_scale = true;
    config.shift = 1;
    require(esp_wifi_set_csi_config(&config), "configure legacy training field");
    require(esp_wifi_set_csi_rx_cb(onCsi, nullptr), "register CSI callback");
    require(esp_wifi_set_csi(true), "enable CSI");
    pingRouter();
    Serial.println("READY classic ESP32 CSI");
}

void loop() {
    CsiFrame frame;
    if (xQueueReceive(frames, &frame, pdMS_TO_TICKS(250)) != pdTRUE) {
        return;
    }
    char line[4 + 2 * sizeof(frame) + 1] = {'C', 'S', 'I', ' '};
    const auto *bytes = reinterpret_cast<const uint8_t *>(&frame);
    for (size_t i = 0; i < sizeof(frame); ++i) {
        line[4 + i * 2] = kHex[bytes[i] >> 4];
        line[5 + i * 2] = kHex[bytes[i] & 0x0f];
    }
    line[sizeof(line) - 1] = '\n';
    Serial.write(reinterpret_cast<const uint8_t *>(line), sizeof(line));
}
