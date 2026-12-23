#pragma once
inline constexpr int WL_CONNECTED = 3, WIFI_STA = 1;
struct MockWifi {
  bool connected = true;
  bool joins = false;
  int status() const { return connected ? WL_CONNECTED : 0; }
  void mode(int) {}
  void begin(const char*, const char*) { connected = joins; }
};
inline MockWifi WiFi;
