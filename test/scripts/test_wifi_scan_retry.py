"""Exercise the production Wi-Fi scan retry decisions with a fake radio."""

from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
cpp = (root / "src/activities/network/WifiSelectionActivity.cpp").read_text()
header = (root / "src/activities/network/WifiSelectionActivity.h").read_text()
start = cpp.index("void WifiSelectionActivity::startWifiScan(")
end = cpp.index("  // Scan complete, process results", start)
methods = cpp[start:end] + "  ++processed;\n  result = scanResult;\n  state = WifiSelectionState::DONE;\n}\n"
settings = header[header.index("  static constexpr uint8_t SCAN_RETRIES"):header.index("  // FreeInkApp hosts")]
harness = r'''
#include <cassert>
#include <cstdint>
#include <vector>

#define LOG_INF(...)
#define LOG_ERR(...)
#define LOG_DBG(...)
enum { WIFI_STA, WIFI_SCAN_RUNNING = -1, WIFI_SCAN_FAILED = -2 };
unsigned long now = 0;
unsigned long millis() { return now; }
void delay(unsigned long ms) { now += ms; }
struct FakeWifi {
  int immediate = 0, asynchronous = 0, starts = 0, results = 2;
  bool station = true, timedOut = false;
  unsigned long requested = 0;
  bool mode(int) { return station; }
  void disconnect() {}
  int scanNetworks(bool) {
    ++starts;
    requested = now;
    if (immediate) { --immediate; return WIFI_SCAN_FAILED; }
    return WIFI_SCAN_RUNNING;
  }
  int scanComplete() {
    if (asynchronous) { --asynchronous; return WIFI_SCAN_FAILED; }
    if (timedOut) return now - requested >= 60000 ? WIFI_SCAN_FAILED : WIFI_SCAN_RUNNING;
    return results;
  }
} WiFi;

enum class WifiSelectionState { SCANNING, DONE, FAILED };
struct WifiSelectionActivity {
  bool autoConnecting = false, manualNetworkListRequested = false;
  int topIndex = 0, processed = 0, result = -1;
  WifiSelectionState state = WifiSelectionState::DONE;
  std::vector<int> networkRowItems, networkStatuses, networks;
  void showWifiScanFailure() { state = WifiSelectionState::FAILED; autoConnecting = false; }
  void requestUpdate() {}
  void startWifiScan(bool);
  void requestWifiScan();
  void handleWifiScanFailure();
  void processWifiScanResults();
''' + settings + "};\n" + methods + r'''
int main() {
  WifiSelectionActivity activity;
  WiFi.immediate = 1;
  WiFi.asynchronous = 1;
  activity.startWifiScan(true);
  now += 499;
  activity.processWifiScanResults();
  assert(WiFi.starts == 1);
  ++now;
  activity.processWifiScanResults();
  assert(WiFi.starts == 2 && activity.autoConnecting);
  activity.processWifiScanResults();
  now += 500;
  activity.processWifiScanResults();
  activity.processWifiScanResults();
  assert(WiFi.starts == 3 && activity.processed == 1 && activity.autoConnecting);

  WiFi = {};
  WiFi.immediate = 100;
  activity.startWifiScan(true);
  for (int i = 0; i < 3; ++i) {
    now += 500;
    activity.processWifiScanResults();
  }
  assert(WiFi.starts == 4 && activity.state == WifiSelectionState::FAILED);

  WiFi = {};
  WiFi.results = 0;
  activity.startWifiScan(false);
  activity.processWifiScanResults();
  assert(WiFi.starts == 1 && activity.result == 0 && !activity.autoConnecting);

  WiFi = {};
  WiFi.timedOut = true;
  activity.startWifiScan(true);
  now += 59999;
  activity.processWifiScanResults();
  assert(activity.state == WifiSelectionState::SCANNING);
  ++now;
  activity.processWifiScanResults();
  assert(WiFi.starts == 1 && activity.state == WifiSelectionState::FAILED);

  WiFi = {};
  WiFi.station = false;
  activity.startWifiScan(true);
  assert(WiFi.starts == 0 && activity.state == WifiSelectionState::FAILED);
}
'''

with tempfile.TemporaryDirectory(prefix="crossink-wifi-scan-") as tmp:
    src, binary = Path(tmp) / "test.cpp", Path(tmp) / "test"
    src.write_text(harness)
    subprocess.run([
        "c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        str(src), "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)

print("PASS: immediate and asynchronous scan refusals, retry cap, empty result, timeout, STA failure")
