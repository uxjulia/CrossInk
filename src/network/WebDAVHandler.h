#pragma once

#include <HalStorage.h>
#include <WebServer.h>

namespace webtransfer {
bool isWebSocketUploadInProgress();

inline bool rejectMutationDuringWebSocketUpload(WebServer& server) {
  if (!isWebSocketUploadInProgress()) return false;
  server.send(423, "text/plain", "A file transfer is in progress");
  return true;
}
}  // namespace webtransfer

class WebDAVHandler : public RequestHandler {
 public:
  // RequestHandler interface
  bool canHandle(WebServer& server, HTTPMethod method, const String& uri) override;
  bool canRaw(WebServer& server, const String& uri) override;
  void raw(WebServer& server, const String& uri, HTTPRaw& raw) override;
  bool handle(WebServer& server, HTTPMethod method, const String& uri) override;

 private:
  // PUT streaming state (raw() is called in chunks)
  HalFile _putFile;
  String _putPath;
  bool _putOk = false;
  bool _putExisted = false;
  size_t _putBytes = 0;
  int _putErrorStatus = 0;

  // WebDAV method handlers
  static void handleOptions(WebServer& s);
  void handlePropfind(WebServer& s);
  void handleGet(WebServer& s);
  void handleHead(WebServer& s);
  void handlePut(WebServer& s);
  void handleDelete(WebServer& s);
  void handleMkcol(WebServer& s);
  void handleMove(WebServer& s);
  void handleCopy(WebServer& s);
  void handleLock(WebServer& s);
  static void handleUnlock(WebServer& s);

  // Utilities
  String getRequestPath(const WebServer& s) const;
  String getDestinationPath(WebServer& s) const;
  void urlEncodePath(const String& path, String& out) const;
  bool isProtectedPath(const String& path) const;
  int getDepth(WebServer& s) const;
  bool getOverwrite(WebServer& s) const;
  void sendPropEntry(WebServer& s, const String& href, bool isDir, size_t size, const String& lastModified) const;
  static String getMimeType(const String& path);
};
