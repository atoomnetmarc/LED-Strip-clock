/**
 * @file ConfigStore.cpp
 * @brief ConfigStore library adapter for the LED strip clock
 *
 * @copyright Marc Ketel
 * SPDX-License-Identifier: Apache-2.0
 */

#include <TZ.h>

#include "ConfigStore.h"
#include "Log.h"

#include <ConfigStore.h>
#include <esp8266/LittleFsJsonStorage.h>

#include <ArduinoJson.h>
#include <LittleFS.h>

namespace configstore {
    Config config;

    static bool defaultsInUse = true;

    static constexpr const char *CONFIG_PATH = "/config.json";
    static constexpr const char *CONFIG_TMP_PATH = "/config.json.tmp";
    static constexpr const char *TAG = "cfg";

    static void loadDefaults() {
        memset(&config, 0, sizeof(config));
        config.brightness = 20;
        config.nightEnabled = false;
        config.nightStart = 21 * 60;
        config.nightEnd = 7 * 60;
        config.nightBrightness = 1;
        strlcpy(config.ssid, "", sizeof(config.ssid));
        strlcpy(config.wifiPassword, "", sizeof(config.wifiPassword));
        strlcpy(config.ntpServer, "pool.ntp.org", sizeof(config.ntpServer));
        {
            const char *tz = TZ_Europe_Amsterdam;
            size_t i = 0;
            while (i < sizeof(config.timezone) - 1 &&
                   (config.timezone[i] = (char)pgm_read_byte(&tz[i])) != '\0') {
                i++;
            }
            config.timezone[i] = '\0';
        }
        strlcpy(config.hostname, "ledstripclock", sizeof(config.hostname));
        strlcpy(config.adminPassword, "very secury ota password", sizeof(config.adminPassword));
    }

    static void applyJson(const JsonDocument &doc, Config &cfg) {
        long b = doc["brightness"] | cfg.brightness;
        cfg.brightness = clampBrightness(b);
        cfg.nightEnabled = doc["nightEnabled"] | cfg.nightEnabled;
        long ns = doc["nightStart"] | cfg.nightStart;
        long ne = doc["nightEnd"] | cfg.nightEnd;
        if (ns >= 0 && ns < 24 * 60) {
            cfg.nightStart = static_cast<uint16_t>(ns);
        }
        if (ne >= 0 && ne < 24 * 60) {
            cfg.nightEnd = static_cast<uint16_t>(ne);
        }
        cfg.nightBrightness = clampBrightness(doc["nightBrightness"] | cfg.nightBrightness);
        strlcpy(cfg.ssid, doc["ssid"] | "", sizeof(cfg.ssid));
        strlcpy(cfg.wifiPassword, doc["wifiPassword"] | "", sizeof(cfg.wifiPassword));
        strlcpy(cfg.ntpServer, doc["ntpServer"] | cfg.ntpServer, sizeof(cfg.ntpServer));
        strlcpy(cfg.timezone, doc["timezone"] | cfg.timezone, sizeof(cfg.timezone));
        strlcpy(cfg.hostname, doc["hostname"] | cfg.hostname, sizeof(cfg.hostname));
        strlcpy(cfg.adminPassword, doc["adminPassword"] | cfg.adminPassword, sizeof(cfg.adminPassword));
    }

    namespace {
        class ClockExtension : public ::config::Extension {
        public:
            const char *name() const override {
                return "ledstripclock";
            }

            bool load(::config::Storage &storage) override {
                config.brightness = clampBrightness(storage.getInt("brightness", config.brightness));
                config.nightEnabled = storage.getBool("nightEnabled", config.nightEnabled);
                config.nightStart = static_cast<uint16_t>(storage.getInt("nightStart", config.nightStart));
                config.nightEnd = static_cast<uint16_t>(storage.getInt("nightEnd", config.nightEnd));
                config.nightBrightness = clampBrightness(storage.getInt("nightBrightness", config.nightBrightness));
                char password[sizeof(config.adminPassword)] = {};
                if (storage.getString("adminPassword", password, sizeof(password))) {
                    strlcpy(config.adminPassword, password, sizeof(config.adminPassword));
                }
                return true;
            }

            bool save(::config::Storage &storage) const override {
                bool ok = true;
                ok = storage.putInt("brightness", config.brightness) && ok;
                ok = storage.putBool("nightEnabled", config.nightEnabled) && ok;
                ok = storage.putInt("nightStart", config.nightStart) && ok;
                ok = storage.putInt("nightEnd", config.nightEnd) && ok;
                ok = storage.putInt("nightBrightness", config.nightBrightness) && ok;
                ok = storage.putString("adminPassword", config.adminPassword) && ok;
                return ok;
            }

            void clear() override {
                loadDefaults();
            }
        };

        ::config::esp8266::LittleFsJsonStorage jsonStorage(CONFIG_PATH, CONFIG_TMP_PATH);
        ::config::ConfigStore store(jsonStorage);
        ClockExtension extension;
    }

    void begin() {
        loadDefaults();

        if (!jsonStorage.begin()) {
            LOGW(TAG, "LittleFS mount failed");
            return;
        }

        store.begin(&extension);

        if (store.hostname()[0] != '\0') {
            strlcpy(config.hostname, store.hostname(), sizeof(config.hostname));
        }
        if (store.timeConfig().timezone[0] != '\0') {
            strlcpy(config.timezone, store.timeConfig().timezone, sizeof(config.timezone));
        }
        if (store.timeConfig().ntpServer[0][0] != '\0') {
            strlcpy(config.ntpServer, store.timeConfig().ntpServer[0], sizeof(config.ntpServer));
        }
        if (store.wifiNetworkCount() > 0) {
            strlcpy(config.ssid, store.wifiNetwork(0).ssid, sizeof(config.ssid));
            strlcpy(config.wifiPassword, store.wifiNetwork(0).pass, sizeof(config.wifiPassword));
        }

        File file = LittleFS.open(CONFIG_PATH, "r");
        if (file) {
            JsonDocument doc;
            const DeserializationError error = deserializeJson(doc, file);
            file.close();
            if (error == DeserializationError::Ok &&
                (doc.containsKey("ssid") || doc.containsKey("brightness"))) {
                applyJson(doc, config);
                defaultsInUse = false;
                save();
            }
        }

        if (config.hostname[0] == '\0') {
            strlcpy(config.hostname, "ledstripclock", sizeof(config.hostname));
        }
        if (config.timezone[0] == '\0') {
            const char *tz = TZ_Europe_Amsterdam;
            size_t i = 0;
            while (i < sizeof(config.timezone) - 1 &&
                   (config.timezone[i] = (char)pgm_read_byte(&tz[i])) != '\0') {
                i++;
            }
            config.timezone[i] = '\0';
        }
        if (config.ntpServer[0] == '\0') {
            strlcpy(config.ntpServer, "pool.ntp.org", sizeof(config.ntpServer));
        }
        if (config.adminPassword[0] == '\0') {
            strlcpy(config.adminPassword, "very secury ota password", sizeof(config.adminPassword));
        }

        if (defaultsInUse) {
            save();
        }
    }

    bool save() {
        bool ok = store.setHostname(config.hostname);

        ::config::WifiNetwork networks[1] = {};
        if (config.ssid[0] != '\0') {
            strlcpy(networks[0].ssid, config.ssid, sizeof(networks[0].ssid));
            strlcpy(networks[0].pass, config.wifiPassword, sizeof(networks[0].pass));
            ok = store.setWifiNetworks(networks, 1) && ok;
        } else {
            ok = store.setWifiNetworks(nullptr, 0) && ok;
        }

        ::config::TimeConfig time = {};
        strlcpy(time.timezone, config.timezone, sizeof(time.timezone));
        strlcpy(time.ntpServer[0], config.ntpServer, sizeof(time.ntpServer[0]));
        ok = store.setTimeConfig(time) && ok;
        ok = extension.save(jsonStorage) && ok;

        if (ok) {
            defaultsInUse = false;
        }
        return ok;
    }

    bool usingDefaults() {
        return defaultsInUse;
    }
}
