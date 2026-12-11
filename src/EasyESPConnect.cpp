#include "EasyESPConnect.h"
#include "EasyESPConnectUI.h"

EasyESPConnect::EasyESPConnect(uint8_t resetPin) : _resetPin(resetPin), _server(80) {
    _resetEnabled = (_resetPin != NO_RESET_PIN);
    _apMode = false;
    _scanStarted = false;
    _buttonPressTime = 0;
}

void EasyESPConnect::setConnectionRecovery(uint32_t reconnectIntervalMs,uint32_t maxDisconnectedMs,bool restartOnLongDisconnect) {

    _reconnectIntervalMs = reconnectIntervalMs;
    _maxDisconnectedMs = maxDisconnectedMs;
    _restartOnLongDisconnect = restartOnLongDisconnect;
}

void EasyESPConnect::_handleWiFiRecovery() {
    const wl_status_t status = WiFi.status();

    if (status == WL_CONNECTED) {
        if (!_wifiWasConnected) {
            log("Wi-Fi reconnected");
            log("IP: " + WiFi.localIP().toString());
        }

        _wifiWasConnected = true;
        _wifiDisconnectedSinceMs = 0;

        if (_apMode) {
            WiFi.softAPdisconnect(true);
            WiFi.mode(WIFI_STA);
            _apMode = false;
            log("Recovery AP stopped; STA mode active");
        }

        return;
    }

    _wifiWasConnected = false;

    if (_ssid.length() == 0) {
        return;
    }

    const uint32_t now = millis();
    if (_wifiDisconnectedSinceMs == 0) {
        _wifiDisconnectedSinceMs = now;
    }

    if (static_cast<uint32_t>(now - _lastReconnectAttemptMs) >= _reconnectIntervalMs) {
        _lastReconnectAttemptMs = now;

        log("Wi-Fi down, forcing clean reconnect cycle...");
        WiFi.disconnect(false, true);

        if (_apMode) {
            WiFi.mode(WIFI_AP_STA);
        }
        else {
            WiFi.mode(WIFI_STA);
        }

        WiFi.begin(_ssid.c_str(), _pass.c_str());
    }

    if (_restartOnLongDisconnect &&
        static_cast<uint32_t>(now - _wifiDisconnectedSinceMs) >= _maxDisconnectedMs) {
        log("Wi-Fi offline too long. Restarting...");
        delay(10);
        ESP.restart();
    }
}

void EasyESPConnect::log(const String& msg, bool newLine) {
#ifdef EASY_ESP_DEBUG
    if (newLine) Serial.println(msg);
    else Serial.print(msg);
#endif
}

void EasyESPConnect::setCustomUI(const String& title, const String& token, const String& themeColour) {
    if (title.length() > 0) _uiTitle = title;
    if (token.length() > 0) _uiToken = token;
    if (themeColour.length() > 0) _uiColour = themeColour;
}

void EasyESPConnect::begin(const char* apName) {
    if (_resetEnabled) {
        pinMode(_resetPin, INPUT_PULLUP);
    }
    else {
        log("Hardware reset pin disabled");
    }

    _prefs.begin("wifi-creds", false);
    _loadCredentials();

    if (_ssid.length() > 0) {
        log(String(F("Attempting to connect to: ")) + _ssid);
        _connectToWiFi();
    }
    else {
        _setupAP(apName);
    }

    WiFi.setAutoReconnect(true);
    WiFi.persistent(true);
    _wifiWasConnected = (WiFi.status() == WL_CONNECTED);
    _wifiDisconnectedSinceMs = _wifiWasConnected ? 0 : millis();
    _lastReconnectAttemptMs = 0;
}

void EasyESPConnect::loop() {
    if (_apMode) {
        _dnsServer.processNextRequest();
        _server.handleClient();
    }

    if (_resetEnabled) {
        if (digitalRead(_resetPin) == LOW) {
            if (_buttonPressTime == 0) _buttonPressTime = millis();
            if (millis() - _buttonPressTime > 5000) {
                log(F("Hardware reset triggered."));
                resetSettings();
            }
        }
        else {
            _buttonPressTime = 0;
        }
    }

    _handleWiFiRecovery();
}

void EasyESPConnect::_setupAP(const char* apName) {
    _apMode = true;

    // Keep AP portal, but also allow STA reconnect attempts
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(apName);

    if (_ssid.length() > 0) {
        WiFi.begin(_ssid.c_str(), _pass.c_str());

        // Wait up to 10 seconds for the saved network
        const uint32_t startMs = millis();
        while (WiFi.status() != WL_CONNECTED && (millis() - startMs) < 10000UL) {
            delay(250);
        }

        if (WiFi.status() == WL_CONNECTED) {
            printf("Connected to Wi-Fi: %s\n", _ssid.c_str());
            printf("IP: %s\n", WiFi.localIP().toString().c_str());
            return; // Portal not needed; loop() switches back to STA mode
        }
    }

    const IPAddress apIp = WiFi.softAPIP();

    printf("\n");
    printf("=== EasyESPConnect: configuration required ===\n");
    printf("Connect to Wi-Fi network: %s\n", apName);
    printf("Open a browser and go to: http://%u.%u.%u.%u\n",
        apIp[0], apIp[1], apIp[2], apIp[3]);
    printf("==============================================\n");

    _setupCaptivePortal();
}

void EasyESPConnect::_setupCaptivePortal() {
    _dnsServer.start(53, "*", WiFi.softAPIP());
    
    // Handle both GET (showing the page) and POST (saving data) on the root path
    _server.on("/", [this]() { _handleRoot(); }); 
    
    _server.on("/scan", [this]() { _handleScan(); });
    
    // Fallback for captive portal detection
    _server.onNotFound([this]() { _handleRoot(); });
    _server.begin();
}

void EasyESPConnect::_handleRoot() {
    // CHECK FOR POST DATA HERE
    if (_server.method() == HTTP_POST) {
        // Match these strings exactly with the 'name' attributes in your HTML
        String s = _server.arg("ssid");
        String p = _server.arg("password"); 

        if (s.length() > 0) {
            _saveCredentials(s, p);
            // Use send_P for PROGMEM HTML
            _server.send_P(200, "text/html", success_html); 
            log(F("Credentials saved. Restarting..."));
            delay(2000);
            ESP.restart();
            return; // Exit to prevent sending the index page
        }
    }

    // Serve the index page for GET requests
    String html = index_html;
    html.replace(F("%TITLE%"), _uiTitle);
    html.replace(F("%TOKEN%"), _uiToken);
    html.replace(F("%THEME_COLOUR%"), _uiColour);
    
    _server.sendHeader(F("Cache-Control"), F("no-cache"));
    _server.send(200, "text/html", html);
}

void EasyESPConnect::_handleScan() {
    if (!_scanStarted) {
        WiFi.scanNetworks(true);
        _scanStarted = true;
        _server.send(200, "application/json", "{\"status\":\"scanning\"}");
        return;
    }
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) {
        _server.send(200, "application/json", "{\"status\":\"scanning\"}");
    } else {
        String json = "{\"status\":\"done\",\"networks\":[";
        for (int i = 0; i < n; i++) {
            json += "\"" + WiFi.SSID(i) + "\"" + (i < n - 1 ? "," : "");
        }
        json += "]}";
        WiFi.scanDelete();
        _scanStarted = false;
        _server.send(200, "application/json", json);
    }
}

void EasyESPConnect::_connectToWiFi() {
    WiFi.mode(WIFI_STA);
    WiFi.begin(_ssid.c_str(), _pass.c_str());
    int count = 0;
    while (WiFi.status() != WL_CONNECTED && count < 20) {
        delay(500);
        log(".", false);
        count++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        log(String(F("\nConnected! IP: ")) + WiFi.localIP().toString());
    } else {
        _setupAP("EasyESP-Recovery");
    }
}

void EasyESPConnect::resetSettings() {
    _prefs.clear();
    delay(500);
    log(F("Credentials erased. Restarting..."));
    ESP.restart();
}

void EasyESPConnect::_loadCredentials() {
    _ssid = _prefs.getString("ssid", "");
    _pass = _prefs.getString("pass", "");
}

void EasyESPConnect::_saveCredentials(const String& s, const String& p) {
    _prefs.putString("ssid", s);
    _prefs.putString("pass", p);
}