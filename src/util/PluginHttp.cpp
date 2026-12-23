#include "PluginHttp.h"

#include <FilePublication.h>
#include <HalStorage.h>
#include <Logging.h>
#include <SecureHttpClient.h>
#include <TransferWriteCheckpoint.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "network/ProtectedPaths.h"
#include "network/WifiPowerSaveGuard.h"
#include "util/TaskWatchdog.h"

namespace {
constexpr size_t MAX_TOKEN_FILE_SIZE = 2 * 1024;

// Resolves the caller's reused TLS session (or `tmp`) into a configured,
// connected client, or nullptr if initialization or the connection failed.
freeink::SecureHttpClient* openClient(freeink::SecureHttpClient* session, freeink::SecureHttpClient& tmp,
                                      const std::string& url, const pluginhttp::Headers& headers, uint32_t timeoutMs,
                                      const std::function<bool()>& shouldAbort) {
  freeink::SecureHttpClient& http = session ? *session : tmp;
  if ((shouldAbort && shouldAbort()) || !pluginhttp::validHeaders(headers)) return nullptr;
  http.setUserAgent("CrossInk");
  // Same trust posture as every other SecureNet consumer: no CA bundle ships
  // with the transport, so verification is skipped; traffic stays encrypted.
  http.setInsecure();
  http.setTimeout(timeoutMs);
  if (!http.begin(url) || !http.connect(shouldAbort)) {
    LOG_ERR("PHTP", "Plugin connection failed");
    return nullptr;
  }
  if (shouldAbort && shouldAbort()) return nullptr;
  // Copy headers only after TLS setup has released its temporary allocations.
  for (const auto& h : headers) http.addHeader(h.first, h.second);
  return &http;
}
}  // namespace

namespace pluginhttp {
bool validHeaders(const Headers& headers) {
  if (headers.size() > 16) return false;
  size_t bytes = 0;
  for (const auto& header : headers) {
    bytes += header.first.size() + header.second.size();
    if (!validHeader(header.first, header.second) || bytes > 4096) return false;
  }
  return true;
}

// True when a dotted-path segment addresses an array index.
static bool segIsIndex(const std::string& seg) { return !seg.empty() && isdigit(static_cast<unsigned char>(seg[0])); }

void splitPath(const std::string& dotted, std::vector<std::string>& out) {
  out.clear();
  out.reserve(static_cast<size_t>(std::count(dotted.begin(), dotted.end(), '.')) + 1);
  size_t start = 0;
  while (start <= dotted.size()) {
    const size_t dot = dotted.find('.', start);
    if (dot == std::string::npos) {
      if (start < dotted.size()) out.push_back(dotted.substr(start));
      break;
    }
    if (dot > start) out.push_back(dotted.substr(start, dot - start));
    start = dot + 1;
  }
}

JsonVariantConst resolvePath(JsonVariantConst node, const std::string& dotted) {
  if (dotted.empty()) return node;
  std::vector<std::string> segs;
  splitPath(dotted, segs);
  for (const auto& seg : segs) {
    if (node.isNull()) break;
    if (segIsIndex(seg)) {
      node = node[atoi(seg.c_str())];
    } else {
      node = node[seg.c_str()];
    }
  }
  return node;
}

std::string variantToString(JsonVariantConst v) {
  if (v.isNull()) return "";
  if (v.is<const char*>()) return v.as<const char*>();
  char buf[24];
  if (v.is<long long>() || v.is<int>()) {
    snprintf(buf, sizeof(buf), "%lld", v.as<long long>());
    return buf;
  }
  return "";
}

void substituteAll(std::string& s, const char* key, const std::string& value) {
  const size_t keyLen = strlen(key);
  size_t pos = 0;
  while ((pos = s.find(key, pos)) != std::string::npos) {
    s.replace(pos, keyLen, value);
    pos += value.size();
  }
}

void readRequest(JsonVariantConst node, const char* defaultMethod, RequestSpec& out) {
  out.url = node["url"] | "";
  out.method = node["method"] | defaultMethod;
  out.body = node["body"] | "";
  readHeaders(node["headers"], out.headers);
}

void readHeaders(JsonVariantConst node, Headers& out) {
  out.clear();
  const JsonObjectConst headers = node.as<JsonObjectConst>();
  out.reserve(headers.size());
  for (JsonPairConst kv : headers) {
    out.emplace_back(kv.key().c_str(), kv.value().as<const char*>() ? kv.value().as<const char*>() : "");
  }
}

std::string urlEncodeQuery(const std::string& s) {
  std::string out;
  out.reserve(s.size() * 3);
  for (const unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += static_cast<char>(c);
    } else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", c);
      out += buf;
    }
  }
  return out;
}

std::string escapeUrl(const std::string& url) {
  const auto kept = [](const unsigned char c) { return c > 0x20 && c < 0x7F; };
  const size_t escaped =
      std::count_if(url.begin(), url.end(), [&](const char c) { return !kept(static_cast<unsigned char>(c)); });
  std::string out;
  out.reserve(url.size() + 2 * escaped);
  for (const unsigned char c : url) {
    if (kept(c)) {
      out += static_cast<char>(c);
    } else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", c);
      out += buf;
    }
  }
  return out;
}

std::string inPluginDir(const std::string& pluginDir, const char* path) {
  if (!path || !path[0] || path[0] == '/') return path ? path : "";
  return pluginDir + "/" + path;
}

// A manifest may not point the firmware at a credential store.
static bool allowedFile(const std::string& file) {
  if (protectedpaths::isPluginPath(file)) return true;
  LOG_ERR("PHTP", "Manifest file not allowed: %s", file.c_str());
  return false;
}

bool loadTokenFromFile(const std::string& file, const std::string& path, std::string& out) {
  out.clear();
  if (file.empty()) return true;  // token-less plugin
  if (!allowedFile(file)) return false;
  if (!FilePublication::recover()) return false;
  std::string raw;
  if (!Storage.readFileToString("PHTP", file, MAX_TOKEN_FILE_SIZE, raw)) return false;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return false;
  out = variantToString(resolvePath(doc.as<JsonVariantConst>(), path));
  return !out.empty();
}

bool saveTokenToFile(const std::string& file, const std::string& path, const std::string& value) {
  if (file.empty()) return false;
  if (!allowedFile(file)) return false;
  JsonDocument doc;
  // Build the nesting the read path expects (numeric segments unsupported).
  std::vector<std::string> segs;
  splitPath(path, segs);
  if (segs.empty()) return false;
  JsonVariant node = doc.to<JsonObject>();
  for (size_t i = 0; i + 1 < segs.size(); i++) node = node[segs[i]].to<JsonObject>();
  node[segs.back()] = value;
  if (doc.overflowed() || measureJson(doc) > MAX_TOKEN_FILE_SIZE) {
    LOG_ERR("PHTP", "Token document exceeds the readable size limit");
    return false;
  }
  std::string out;
  serializeJson(doc, out);
  if (!FilePublication::recover()) return false;
  std::string partial;
  if (!FilePublication::stagePath(file, "plugin-token", partial)) return false;
  HalFile f;
  if (!Storage.openFileForWrite("PHTP", partial, f)) return false;
  const bool written = f.write(out.data(), out.size()) == out.size();
  const bool closed = f.close();
  if (!written || !closed || !FilePublication::publish(partial.c_str(), file.c_str())) {
    LOG_ERR("PHTP", "Token write failed: %s", file.c_str());
    Storage.remove(partial.c_str());
    return false;
  }
  return true;
}

void loadConfigFile(const std::string& file, Headers& out) {
  out.clear();
  if (file.empty()) return;
  if (!allowedFile(file)) return;
  std::string raw;
  if (!Storage.readFileToString("PHTP", file, MAX_TOKEN_FILE_SIZE, raw)) return;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok) return;
  const JsonObjectConst fields = doc.as<JsonObjectConst>();
  out.reserve(fields.size());
  for (JsonPairConst kv : fields) {
    out.emplace_back(kv.key().c_str(), variantToString(kv.value()));
  }
}

int request(freeink::SecureHttpClient* session, const std::string& url, const std::string& method,
            const std::string& body, const Headers& headers, String& out, const size_t maxResponse,
            Headers* responseHeaders, const std::function<bool()>& shouldAbort, uint32_t timeoutMs) {
  // Bound the input before encoding, and validate the actual outgoing URL.
  if (url.size() > 2048) {
    LOG_ERR("PHTP", "Plugin URL exceeds request limit");
    return -1;
  }
  const std::string escapedUrl = escapeUrl(url);
  if (!validRequest(escapedUrl, method) || !validHeaders(headers)) {
    LOG_ERR("PHTP", "Invalid plugin request");
    return -1;
  }
  const uint32_t started = millis();
  const auto abort = [&] {
    resetTaskWatchdogIfSubscribed();
    return static_cast<uint32_t>(millis() - started) >= 60000 || (shouldAbort && shouldAbort());
  };
  WifiPowerSaveGuard psGuard;
  freeink::SecureHttpClient tmp;
  freeink::SecureHttpClient* httpPtr = openClient(session, tmp, escapedUrl, headers, timeoutMs, abort);
  if (!httpPtr) return -1;
  freeink::SecureHttpClient& http = *httpPtr;

  out.remove(0);
  size_t reserved = 0;
  bool overflow = false;
  const int status = http.sendRequest(
      method.c_str(), reinterpret_cast<const uint8_t*>(body.data()), body.size(),
      [&](const uint8_t* data, size_t len) {
        if (len > maxResponse - out.length()) {
          overflow = true;
          return false;
        }
        const size_t needed = out.length() + len;
        // Grow geometrically instead of reallocating for every network chunk.
        if (needed > reserved) reserved = std::min(maxResponse, std::max(needed, reserved * 2));
        if (!out.reserve(reserved) || !out.concat(reinterpret_cast<const char*>(data), len)) {
          overflow = true;
          return false;
        }
        return true;
      },
      abort);
  if (responseHeaders) *responseHeaders = http.getHeaders();
  // Error statuses still return their body: OAuth device-code polling carries
  // its state ("authorization_pending") in 4xx response bodies.
  if (overflow || status < 0 || !http.responseComplete()) {
    LOG_ERR("PHTP", "API request failed: status=%d overflow=%d complete=%d %s", status, overflow,
            http.responseComplete(), url.c_str());
    return -1;
  }
  return status;
}

int requestToFile(freeink::SecureHttpClient* session, const std::string& url, const std::string& method,
                  const std::string& body, const Headers& headers, const char* destPath, const size_t maxResponse,
                  const std::function<bool()>& shouldAbort, uint32_t timeoutMs) {
  // Bound the input before encoding, and validate the actual outgoing URL.
  if (url.size() > 2048) {
    LOG_ERR("PHTP", "Plugin URL exceeds request limit");
    return -1;
  }
  const std::string escapedUrl = escapeUrl(url);
  if (!validRequest(escapedUrl, method) || !validHeaders(headers)) {
    LOG_ERR("PHTP", "Invalid plugin request");
    return -1;
  }
  const uint32_t started = millis();
  const auto abort = [&] {
    resetTaskWatchdogIfSubscribed();
    return static_cast<uint32_t>(millis() - started) >= 60000 || (shouldAbort && shouldAbort());
  };
  WifiPowerSaveGuard psGuard;
  freeink::SecureHttpClient tmp;
  freeink::SecureHttpClient* httpPtr = openClient(session, tmp, escapedUrl, headers, timeoutMs, abort);
  if (!httpPtr) return -1;
  freeink::SecureHttpClient& http = *httpPtr;

  int status = -1;
  bool writeOk = true;
  size_t written = 0;
  {
    HalFile file;
    if (!Storage.openFileForWrite("PHTP", destPath, file)) return -1;
    status = http.sendRequest(
        method.c_str(), reinterpret_cast<const uint8_t*>(body.data()), body.size(),
        [&](const uint8_t* data, size_t len) {
          if (len > maxResponse - written) {
            writeOk = false;
            return false;
          }
          if (!FsHelpers::writeAndCheckpoint(file, data, len)) {
            writeOk = false;
            return false;
          }
          written += len;
          return true;
        },
        abort);
    writeOk = file.close() && writeOk;
    // Closed before publishing or removing the destination.
  }
  if (!writeOk || status < 0 || !http.responseComplete()) {
    LOG_ERR("PHTP", "API request (to file) failed: status=%d writeOk=%d complete=%d %s", status, writeOk,
            http.responseComplete(), url.c_str());
    Storage.remove(destPath);
    return -1;
  }
  return status;
}

bool mintPasswordToken(freeink::SecureHttpClient* session, const std::string& url, const std::string& method,
                       const std::string& body, const Headers& headers, const std::string& tokenPath,
                       std::string& outToken, const std::function<bool()>& shouldAbort, uint32_t timeoutMs) {
  String response;
  constexpr size_t MAX_AUTH_RESPONSE = 8 * 1024;
  const int status =
      request(session, url, method, body, headers, response, MAX_AUTH_RESPONSE, nullptr, shouldAbort, timeoutMs);
  if (status < 200 || status >= 300) return false;
  JsonDocument doc;
  if (deserializeJson(doc, response) != DeserializationError::Ok) return false;
  outToken = variantToString(resolvePath(doc.as<JsonVariantConst>(), tokenPath));
  return !outToken.empty();
}

}  // namespace pluginhttp
