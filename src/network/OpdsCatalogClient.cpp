#include "OpdsCatalogClient.h"

#include <Logging.h>
#include <Memory.h>
#include <OpdsAuthChallenge.h>

HttpDownloader::DownloadError OpdsCatalogClient::get(const std::string& url, const HttpDownloader::DataCallback& body,
                                                     const std::string& username, const std::string& password,
                                                     HttpDownloader::DownloadOptions options,
                                                     HttpRequestDiagnostics* diagnostics) {
  HttpRequestDiagnostics local;
  if (!diagnostics) diagnostics = &local;
  const bool probeBasic = !basic && !username.empty();
  std::unique_ptr<OpdsAuthChallenge> challenge;
  if (probeBasic) {
    // Keep the SAX scratch out of the handshake and ordinary feed requests.
    // The downloader invokes this only for bytes from a 401 response body.
    options.authChallenge = [&challenge](const uint8_t* data, size_t size) {
      if (size == 0) return true;
      if (!challenge) {
        challenge = makeUniqueNoThrow<OpdsAuthChallenge>();
        if (!challenge) {
          LOG_ERR("OPDS", "Cannot allocate authentication parser");
          return false;
        }
      }
      return challenge->write(data, size);
    };
  }
  const std::string empty;
  auto result = HttpDownloader::streamUrl(url, body, nullptr, basic ? username : empty, basic ? password : empty,
                                          options, diagnostics);
  if (result != HttpDownloader::UNAUTHORIZED || diagnostics->status != 401 || !probeBasic ||
      !diagnostics->authorizationOriginMatched ||
      !(diagnostics->basicChallenge || (diagnostics->challengeComplete && challenge && challenge->offersBasic())))
    return result;
  // Exactly one retry. Only the original credential origin can authorize it;
  // redirects still use HttpDownloader's per-hop credential/downgrade policy.
  options.authChallenge = nullptr;
  challenge.reset();
  result = HttpDownloader::streamUrl(url, body, nullptr, username, password, options, diagnostics);
  basic = result == HttpDownloader::OK;
  return result;
}
