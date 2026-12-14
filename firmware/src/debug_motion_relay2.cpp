#if defined(AVTOSTAR_ROLE) && AVTOSTAR_ROLE == 4
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <sntp.h>
#include <time.h>
#include <string.h>
#if __has_include("debug_motion_config.local.hpp")
#include "debug_motion_config.local.hpp"
#endif
#include "debug_motion_config.example.hpp"

namespace {
constexpr uint8_t relayPins[] = {4, 5};
constexpr uint8_t pirPin = 12;
constexpr uint8_t rs485Dir = 16;
constexpr uint32_t warmupMs = 60000;
constexpr uint32_t holdMs = 60000;
constexpr uint16_t darkOn = 250, darkOff = 350;
bool relay[2] = {false, false};
bool autoMode = false, dark = false, motion = false, sampled = false;
uint16_t light = 0;
uint32_t started, lastSample, lastMotion, lastReport;
char command[40];
size_t used = 0;
bool discard = false;
bool ntpStarted = false;

void setRelay(unsigned i, bool on) {
    relay[i] = on;
    digitalWrite(relayPins[i], on == bool(DEBUG_RELAY_ACTIVE_HIGH) ? HIGH : LOW);
}
void status() {
    time_t now = time(nullptr);
    char utc[25] = "UNSYNCED";
    if (now >= 1704067200) {
        tm value{};
        if (gmtime_r(&now, &value))
            strftime(utc, sizeof(utc), "%Y-%m-%dT%H:%M:%SZ", &value);
    }
    Serial.printf("UTC=%s WiFi=%s IP=%s ADC=%u DARK=%u PIR=%u R1=%u R2=%u AUTO=%u WARMUP=%u\n",
        utc, WiFi.status() == WL_CONNECTED ? "UP" : "DOWN",
        WiFi.localIP().toString().c_str(), unsigned(light), unsigned(dark),
        unsigned(motion), unsigned(relay[0]), unsigned(relay[1]), unsigned(autoMode),
        unsigned(uint32_t(millis()-started) < warmupMs));
}
void handle(const char* s) {
    if (!strcmp(s, "STATUS")) { status(); return; }
    if (!strcmp(s, "AUTO ON")) {
        setRelay(0, false);
        autoMode = true;
    } else if (!strcmp(s, "AUTO OFF")) {
        autoMode = false;
        setRelay(0, false);
    } else if (!strcmp(s, "R1 ON") || !strcmp(s, "R1 OFF")) {
        autoMode = false;
        setRelay(0, !strcmp(s, "R1 ON"));
    } else if (!strcmp(s, "R2 ON") || !strcmp(s, "R2 OFF")) {
        setRelay(1, !strcmp(s, "R2 ON"));
    } else if (!strcmp(s, "ALL OFF")) {
        autoMode = false;
        setRelay(0, false); setRelay(1, false);
    } else {
        Serial.println("STATUS | R1 ON/OFF | R2 ON/OFF | AUTO ON/OFF | ALL OFF");
        return;
    }
    status();
}
void readSerial() {
    for (unsigned n = 0; n < 128 && Serial.available(); ++n) {
        char c = char(Serial.read());
        if (c == '\r' || c == '\n') {
            if (!discard && used) { command[used] = 0; handle(command); }
            used = 0; discard = false;
        } else if (!discard) {
            if (used < sizeof(command)-1) command[used++] = c;
            else { discard = true; used = 0; }
        }
    }
}
}
void setup() {
    // Preload inactive output levels before enabling output drivers.
    for (unsigned i = 0; i < 2; ++i) {
        setRelay(i, false);
        pinMode(relayPins[i], OUTPUT);
        setRelay(i, false);
    }
    digitalWrite(rs485Dir, LOW);
    pinMode(rs485Dir, OUTPUT);
    digitalWrite(rs485Dir, LOW);
    pinMode(pirPin, INPUT);
    Serial.begin(115200);
    started = millis();
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    sntp_servermode_dhcp(0);
    if (strlen(DEBUG_WIFI_SSID)) {
        WiFi.setAutoReconnect(true);
        WiFi.begin(DEBUG_WIFI_SSID, DEBUG_WIFI_PASSWORD);
    }
    Serial.println("\nAVTOSTAR ESP12F | debug_motion_relay2 v0.1 | both relays OFF");
    Serial.println("STATUS | R1 ON/OFF | R2 ON/OFF | AUTO ON/OFF | ALL OFF");
    if (!strlen(DEBUG_WIFI_SSID) || !strlen(DEBUG_NTP_SERVER))
        Serial.println("Set local WiFi and home NTP server in debug_motion_config.local.hpp");
}
void loop() {
    const uint32_t now = millis();
    readSerial();
    if (!ntpStarted && WiFi.status() == WL_CONNECTED && strlen(DEBUG_NTP_SERVER)) {
        configTime(0, 0, DEBUG_NTP_SERVER);
        ntpStarted = true;
    }
    if (!sampled || uint32_t(now-lastSample) >= 50) {
        lastSample = now;
        const uint16_t raw = analogRead(A0);
        const uint16_t level = DEBUG_LIGHT_BRIGHT_HIGH ? raw : 1023-raw;
        light = sampled ? (7u*light + level + 4u)/8u : level;
        sampled = true;
        if (light <= darkOn) dark = true;
        else if (light >= darkOff) dark = false;
        motion = digitalRead(pirPin) == HIGH;
        if (autoMode && uint32_t(now-started) >= warmupMs) {
            if (motion && (dark || relay[0])) {
                lastMotion = now;
                setRelay(0, true);
            }
            if (relay[0] && uint32_t(now-lastMotion) >= holdMs)
                setRelay(0, false);
        }
    }
    if (uint32_t(now-lastReport) >= 1000) {
        lastReport = now;
        status();
    }
    delay(1);
}
#endif
