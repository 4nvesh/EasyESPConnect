#ifndef EASY_ESP_CONNECT_H
#define EASY_ESP_CONNECT_H

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <ESPmDNS.h>

// Comment this line to remove all Serial debugging and save Flash/RAM
#define EASY_ESP_DEBUG 

class EasyESPConnect {
public:
    static constexpr uint8_t NO_RESET_PIN = 0xFF; // disabled reset button

    EasyESPConnect(uint8_t resetPin = 27);

    // Optimized with const String& to save RAM
    void setCustomUI(const String& title, const String& token, const String& themeColour);

    void begin(const char* apName = "EasyESP-Config");
    void loop();
    void resetSettings();

    // New: Wi-Fi recovery policy
    void setConnectionRecovery(
        uint32_t reconnectIntervalMs = 15000UL,
        uint32_t maxDisconnectedMs = 180000UL,
        bool restartOnLongDisconnect = true);

private:
    uint8_t _resetPin;
    bool _resetEnabled = true;
    unsigned long _buttonPressTime;
    bool _apMode;
    bool _scanStarted;
    String _ssid, _pass;

    String _uiTitle = "EasyESP Connect";
    String _uiToken = "1xTARS1HA26AP2";
    String _uiColour = "#DFECEA";

    WebServer _server;
    DNSServer _dnsServer;
    Preferences _prefs;

    // New: recovery state
    uint32_t _reconnectIntervalMs = 15000UL;
    uint32_t _maxDisconnectedMs = 180000UL;
    bool _restartOnLongDisconnect = true;
    uint32_t _wifiDisconnectedSinceMs = 0;
    uint32_t _lastReconnectAttemptMs = 0;
    bool _wifiWasConnected = false;

    void _setupAP(const char* apName);
    void _handleRoot();
    void _handleScan();
    void _connectToWiFi();
    void _loadCredentials();
    void _saveCredentials(const String& s, const String& p);
    void _setupCaptivePortal();
    
    // NEW: recovery worker
    void _handleWiFiRecovery();

    // Internal helper for conditional logging
    void log(const String& msg, bool newLine = true);
};

#endif