#if CROSSPOINT_DESSEN_APPS
#include "HomeApps.h"

#include <ArduinoJson.h>
#include <BoardConfig.h>
#include <HalGPIO.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include "DessenPathPolicy.h"
#include "PluginLocations.h"

namespace {
constexpr size_t MAX_MANIFEST_SIZE = 8 * 1024;
bool regularAppFile(const std::string& path);
bool meetsRequirements(JsonVariantConst value) {
  // The manifest is optional for requirements but an unknown or malformed
  // requirement must never cause an incompatible launcher to auto-run.
  if (value.isUnbound()) return true;
  if (!value.is<JsonArrayConst>()) return false;
  const auto& pins = BoardConfig::ACTIVE.input;
  const bool hasButtons = BoardConfig::isMetalioEInk4Plus() || pins.adcLadderPin >= 0 || pins.back >= 0 ||
                          pins.confirm >= 0 || pins.left >= 0 || pins.right >= 0 || pins.up >= 0 || pins.down >= 0;
  for (const auto requirement : value.as<JsonArrayConst>()) {
    if (!requirement.is<const char*>()) return false;
    const char* name = requirement.as<const char*>();
    if (!strcmp(name, "touch")) {
      if (!gpio.hasTouch()) return false;
    } else if (!strcmp(name, "buttons")) {
      if (!hasButtons) return false;
    } else if (!strcmp(name, "psram")) {
      if (!psramHeapAvailable()) return false;
    } else {
      return false;
    }
  }
  return true;
}
}  // namespace

bool isInstalledDessenApp(const std::string& path, const bool requireHome) {
  if (!dessenpath::canonical(path) || path.size() < 9 || path.compare(path.size() - 8, 8, "/app.bin") != 0)
    return false;
  const std::string directory = path.substr(0, path.size() - 8);
  const auto slash = directory.find_last_of('/');
  if (slash == std::string::npos) return false;
  const auto name = directory.substr(slash + 1);
  if (!PluginLocations::validName(name) || PluginLocations::findPluginDir(name.c_str()) != directory ||
      !regularAppFile(path))
    return false;
  std::string raw;
  if (!Storage.readFileToString("HOME", directory + "/manifest.json", MAX_MANIFEST_SIZE, raw)) return false;
  JsonDocument filter;
  filter["home"] = true;
  filter["requires"] = true;
  JsonDocument doc;
  return deserializeJson(doc, raw, DeserializationOption::Filter(filter)) == DeserializationError::Ok &&
         meetsRequirements(doc["requires"]) && (!requireHome || (doc["home"].is<bool>() && doc["home"].as<bool>()));
}

namespace {
bool regularAppFile(const std::string& path) {
  HalFile file;
  if (!Storage.openFileForRead("HOME", path, file)) return false;
  const bool regular = !file.isDirectory();
  file.close();
  return regular;
}
}  // namespace

std::vector<HomeApp> scanHomeApps() {
  std::vector<HomeApp> apps;
  if (!psramHeapAvailable() && ESP.getFreeHeap() < 24 * 1024) {
    LOG_ERR("DSN", "Insufficient memory for Home launcher scan");
    return apps;
  }
  apps.reserve(PluginLocations::MAX_PLUGINS);
  for (const PluginLocations::Entry& e : PluginLocations::scanPlugins()) {
    if (apps.size() >= PluginLocations::MAX_PLUGINS) break;
    const std::string appBin = e.dir + "/app.bin";
    if (!e.hasManifest || !dessenpath::canonical(appBin) || !regularAppFile(appBin)) continue;

    std::string raw;
    if (!Storage.readFileToString("HOME", e.dir + "/manifest.json", MAX_MANIFEST_SIZE, raw)) continue;
    JsonDocument filter;
    filter["home"] = true;
    filter["requires"] = true;
    filter["title"] = true;
    JsonDocument doc;
    if (deserializeJson(doc, raw, DeserializationOption::Filter(filter)) != DeserializationError::Ok) continue;
    if (!meetsRequirements(doc["requires"]) || !(doc["home"].is<bool>() && doc["home"].as<bool>())) continue;

    HomeApp app;
    const char* title = doc["title"] | "";
    app.title = title[0] && strlen(title) <= 120 ? title : e.name;
    app.appPath = appBin;
    apps.push_back(std::move(app));
  }
  return apps;
}

#endif  // CROSSPOINT_DESSEN_APPS
