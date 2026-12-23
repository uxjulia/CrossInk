#pragma once
#include <optional>
#include <string>
struct MockWifiStore {
  struct Credential {
    std::string ssid, password;
  };
  bool hasCredential = false;
  std::optional<Credential> findCredential(const std::string&) const {
    if (!hasCredential) return std::nullopt;
    return Credential{"fixture", ""};
  }
  std::string getLastConnectedSsid() const { return "fixture"; }
};
inline MockWifiStore WIFI_STORE;
