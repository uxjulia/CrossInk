#include <gtest/gtest.h>

#include "CrossPointSettings.h"
#include "OpdsServerStore.h"
#include "util/OpdsDownloadFolder.h"

// The legacy global settings are outside this store's test; migration uses only
// their existing OPDS fields and save method.
void CrossPointSettings::toJson(JsonDocument&) const {}
uint8_t CrossPointSettings::defaultIndexingMethod() { return INDEXING_FULL_SECTION; }
uint8_t CrossPointSettings::defaultUiScale() { return 1; }
bool CrossPointSettings::saveToFile() const { return true; }

TEST(OpdsServerStoreTest, ExistingValuesAndUnknownDefaultsRemainCompatible) {
  EXPECT_EQ(static_cast<unsigned>(OpdsFilenameFormat::AUTHOR_TITLE), 0u);
  EXPECT_EQ(static_cast<unsigned>(OpdsFilenameFormat::TITLE_AUTHOR), 1u);
  EXPECT_EQ(opdsFilenameFormatFromJson(nullptr), OpdsFilenameFormat::AUTHOR_TITLE);
  EXPECT_EQ(opdsFilenameFormatFromJson(""), OpdsFilenameFormat::AUTHOR_TITLE);
  EXPECT_EQ(opdsFilenameFormatFromJson("future_format"), OpdsFilenameFormat::AUTHOR_TITLE);
  EXPECT_STREQ(opdsFilenameFormatToJson(static_cast<OpdsFilenameFormat>(255)), "author_title");
}

TEST(OpdsServerStoreTest, SavesAndReloadsFilenameOptionsWithoutChangingCredentials) {
  Storage.reset();
  auto& store = OPDS_STORE;
  store.release();
  store.loadFromFile();
  const OpdsFilenameFormat formats[] = {OpdsFilenameFormat::AUTHOR_TITLE, OpdsFilenameFormat::TITLE_AUTHOR,
                                        OpdsFilenameFormat::TITLE_AUTHOR};
  for (size_t i = 0; i < 3; ++i) {
    OpdsServer server{"Library", "https://example.test/opds", "reader", "secret", formats[i], {}, i == 2, {}};
    ASSERT_TRUE(store.addServer(server));
  }
  store.release();
  ASSERT_TRUE(store.loadFromFile());
  ASSERT_EQ(store.getCount(), 3u);
  for (size_t i = 0; i < 3; ++i) {
    ASSERT_NE(store.getServer(i), nullptr);
    EXPECT_EQ(store.getServer(i)->filenameFormat, formats[i]);
    EXPECT_EQ(store.getServer(i)->useServerFilename, i == 2);
    EXPECT_EQ(store.getServer(i)->username, "reader");
    EXPECT_EQ(store.getServer(i)->password, "secret");
  }
}

TEST(OpdsServerStoreTest, OldMissingOrUnknownFieldsLoadAsAuthorTitle) {
  Storage.reset();
  Storage.put(
      OpdsServerStore::getFilePath(),
      R"({"servers":[{"name":"old"},{"filenameFormat":"future_format"},{"filenameFormat":"title_author"},{"filenameFormat":"server_filename"}]})");
  auto& store = OPDS_STORE;
  store.release();
  ASSERT_TRUE(store.loadFromFile());
  ASSERT_EQ(store.getCount(), 4u);
  EXPECT_EQ(store.getServer(0)->filenameFormat, OpdsFilenameFormat::AUTHOR_TITLE);
  EXPECT_EQ(store.getServer(1)->filenameFormat, OpdsFilenameFormat::AUTHOR_TITLE);
  EXPECT_EQ(store.getServer(2)->filenameFormat, OpdsFilenameFormat::TITLE_AUTHOR);
  EXPECT_EQ(store.getServer(3)->filenameFormat, OpdsFilenameFormat::AUTHOR_TITLE);
  EXPECT_FALSE(store.getServer(0)->useServerFilename);
  EXPECT_FALSE(store.getServer(1)->useServerFilename);
  EXPECT_FALSE(store.getServer(2)->useServerFilename);
  EXPECT_TRUE(store.getServer(3)->useServerFilename);
  ASSERT_TRUE(store.saveToFile());
  store.release();
  ASSERT_TRUE(store.loadFromFile());
  EXPECT_TRUE(store.getServer(3)->useServerFilename);
}

TEST(OpdsServerStoreTest, FilenamePartialUpdatesPreserveBothOptionsAndMigrateLegacySelection) {
  JsonDocument doc;
  OpdsServer server;
  EXPECT_FALSE(server.useServerFilename);
  server.filenameFormat = OpdsFilenameFormat::TITLE_AUTHOR;
  server.useServerFilename = true;
  ASSERT_EQ(deserializeJson(doc, R"({"name":"Older client"})"), DeserializationError::Ok);
  ASSERT_TRUE(applyOpdsFilenameSettings(doc.as<JsonVariantConst>(), server));
  EXPECT_EQ(server.filenameFormat, OpdsFilenameFormat::TITLE_AUTHOR);
  EXPECT_TRUE(server.useServerFilename);
  doc["useServerFilename"] = false;
  ASSERT_TRUE(applyOpdsFilenameSettings(doc.as<JsonVariantConst>(), server));
  EXPECT_EQ(server.filenameFormat, OpdsFilenameFormat::TITLE_AUTHOR);
  EXPECT_FALSE(server.useServerFilename);
  ASSERT_EQ(deserializeJson(doc, R"({"filenameFormat":"server_filename"})"), DeserializationError::Ok);
  ASSERT_TRUE(applyOpdsFilenameSettings(doc.as<JsonVariantConst>(), server));
  EXPECT_EQ(server.filenameFormat, OpdsFilenameFormat::AUTHOR_TITLE);
  EXPECT_TRUE(server.useServerFilename);
  // An explicit toggle value wins over a legacy format in mixed-client updates.
  doc["useServerFilename"] = false;
  ASSERT_TRUE(applyOpdsFilenameSettings(doc.as<JsonVariantConst>(), server));
  EXPECT_FALSE(server.useServerFilename);
  for (const char* json : {R"({"useServerFilename":null})", R"({"useServerFilename":1})",
                           R"({"useServerFilename":"false"})", R"({"useServerFilename":[]})"}) {
    ASSERT_EQ(deserializeJson(doc, json), DeserializationError::Ok);
    EXPECT_FALSE(applyOpdsFilenameSettings(doc.as<JsonVariantConst>(), server)) << json;
    EXPECT_FALSE(server.useServerFilename);
  }
}

TEST(OpdsServerStoreTest, DownloadFoldersRoundTripAndOldServersInheritLiveDefault) {
  Storage.reset();
  Storage.put(
      OpdsServerStore::getFilePath(),
      R"({"servers":[{"name":"Old"},{"name":"Root","downloadFolder":"/"},{"name":"Custom","downloadFolder":" Books//Calibre/ "}]})");
  auto& store = OPDS_STORE;
  store.release();
  ASSERT_TRUE(store.loadFromFile());
  EXPECT_TRUE(store.getServer(0)->downloadFolder.empty());
  EXPECT_EQ(store.getServer(1)->downloadFolder, "/");
  EXPECT_EQ(store.getServer(2)->downloadFolder, "/Books/Calibre");
  EXPECT_STREQ(OpdsDownloadFolder::effective(store.getServer(0)->downloadFolder, "/NewDefault"), "/NewDefault");
  EXPECT_STREQ(OpdsDownloadFolder::effective(store.getServer(1)->downloadFolder, "/NewDefault"), "/");
  EXPECT_STREQ(OpdsDownloadFolder::effective(store.getServer(2)->downloadFolder, "/NewDefault"), "/Books/Calibre");
  ASSERT_TRUE(store.saveToFile());
  store.release();
  ASSERT_TRUE(store.loadFromFile());
  EXPECT_TRUE(store.getServer(0)->downloadFolder.empty());
  EXPECT_EQ(store.getServer(1)->downloadFolder, "/");
  EXPECT_EQ(store.getServer(2)->downloadFolder, "/Books/Calibre");
}

TEST(OpdsServerStoreTest, PartialJsonUpdatesPreserveOrExplicitlyClearOverride) {
  JsonDocument doc;
  std::string folder = "/Books/Calibre";
  ASSERT_EQ(deserializeJson(doc, R"({"name":"Older client"})"), DeserializationError::Ok);
  EXPECT_TRUE(applyOpdsDownloadFolder(doc.as<JsonVariantConst>(), folder));
  EXPECT_EQ(folder, "/Books/Calibre");
  doc["downloadFolder"] = "";
  EXPECT_TRUE(applyOpdsDownloadFolder(doc.as<JsonVariantConst>(), folder));
  EXPECT_TRUE(folder.empty());
  doc["downloadFolder"] = "/";
  EXPECT_TRUE(applyOpdsDownloadFolder(doc.as<JsonVariantConst>(), folder));
  EXPECT_EQ(folder, "/");
  for (const char* json : {R"({"downloadFolder":null})", R"({"downloadFolder":42})", R"({"downloadFolder":[]})",
                           R"({"downloadFolder":"/Books/../secret"})", R"({"downloadFolder":"/Books\u0000hidden"})"}) {
    ASSERT_EQ(deserializeJson(doc, json), DeserializationError::Ok);
    EXPECT_FALSE(applyOpdsDownloadFolder(doc.as<JsonVariantConst>(), folder)) << json;
    EXPECT_EQ(folder, "/");
  }
}

TEST(OpdsServerStoreTest, InvalidFoldersAndFailedSavesLeaveServerUnchanged) {
  Storage.reset();
  auto& store = OPDS_STORE;
  store.release();
  store.loadFromFile();
  OpdsServer server;
  server.name = "Calibre";
  server.downloadFolder = "/Books/Calibre";
  Storage.failNextWrite();
  EXPECT_FALSE(store.addServer(server));
  EXPECT_EQ(store.getCount(), 0u);
  ASSERT_TRUE(store.addServer(server));
  server.downloadFolder = "/Books/New";
  server.useServerFilename = true;
  Storage.failNextWrite();
  EXPECT_FALSE(store.updateServer(0, server));
  EXPECT_EQ(store.getServer(0)->downloadFolder, "/Books/Calibre");
  EXPECT_FALSE(store.getServer(0)->useServerFilename);
  server.downloadFolder = "/Books/../secret";
  EXPECT_FALSE(store.updateServer(0, server));
  EXPECT_EQ(store.getServer(0)->downloadFolder, "/Books/Calibre");
  EXPECT_FALSE(store.addServer(server));
  EXPECT_EQ(store.getCount(), 1u);
}

TEST(OpdsDownloadFolderTest, NormalizesPathsAndRejectsUnsafeOrOverlongValues) {
  std::string result = "unchanged";
  for (const auto& input : {"", " \t ", "/", "///", "Books", " /Books//Calibre/ \t"}) {
    ASSERT_TRUE(OpdsDownloadFolder::normalize(input, result)) << input;
    EXPECT_TRUE(result.empty() || result.front() == '/');
  }
  EXPECT_EQ(result, "/Books/Calibre");
  for (const auto& input : {"/Books/../Hidden", "/Books/./Hidden", "/Books/name.", "/Books/name /More", "/Books/a:b",
                            "/Books/a\\b", "/Books/a\nb"}) {
    result = "unchanged";
    EXPECT_FALSE(OpdsDownloadFolder::normalize(input, result)) << input;
    EXPECT_EQ(result, "unchanged");
  }
  EXPECT_TRUE(OpdsDownloadFolder::normalize("/" + std::string(62, 'a'), result));
  EXPECT_FALSE(OpdsDownloadFolder::normalize("/" + std::string(63, 'a'), result));
  EXPECT_FALSE(OpdsDownloadFolder::normalize(std::string(63, 'a'), result));
  // The limit is UTF-8 bytes, not characters; never truncate a multi-byte name.
  std::string utf8;
  for (int i = 0; i < 31; ++i) utf8 += "é";
  EXPECT_TRUE(OpdsDownloadFolder::normalize(utf8, result));
  utf8 += "é";
  EXPECT_FALSE(OpdsDownloadFolder::normalize(utf8, result));
}

TEST(OpdsServerStoreTest, CustomHeadersStayInTheirSlotsAndValuesAreNotPlaintext) {
  Storage.reset();
  auto& store = OPDS_STORE;
  store.release();
  store.loadFromFile();
  OpdsServer server;
  server.name = "Library";
  server.url = "https://library.test/opds";
  ASSERT_TRUE(parseOpdsCustomHeader("CF-Access-Client-Secret: hidden:token", server.customHeaders[1]));
  ASSERT_TRUE(store.addServer(server));
  JsonDocument disk;
  store.toJson(disk);
  EXPECT_TRUE(disk["servers"][0]["headers"][0]["name"].isNull());
  EXPECT_NE(disk["servers"][0]["headers"][1]["value_obf"].as<std::string>(), "hidden:token");
  store.release();
  ASSERT_TRUE(store.loadFromFile());
  const auto* saved = store.getServer(0);
  ASSERT_NE(saved, nullptr);
  EXPECT_TRUE(saved->customHeaders[0].name.empty());
  EXPECT_EQ(saved->customHeaders[1].value, "hidden:token");
  ASSERT_EQ(saved->activeCustomHeaders().size(), 1u);
}

TEST(OpdsServerStoreTest, RejectsUnsafeHeaderOverridesAndDistinguishesServerOrigins) {
  HttpHeader header;
  EXPECT_TRUE(parseOpdsCustomHeader("X-Service-Token: 123", header));
  EXPECT_FALSE(parseOpdsCustomHeader("X-Service-Token: 12\r\nX-Forged: 4", header));
  EXPECT_FALSE(parseOpdsCustomHeader("rAnGe: bytes=0-", header));
  EXPECT_FALSE(parseOpdsCustomHeader("Host: other.test", header));
  EXPECT_TRUE(parseOpdsCustomHeader("", header));
  EXPECT_TRUE(header.name.empty());
  EXPECT_TRUE(sameOpdsServerOrigin("https://example.test/opds", "https://EXAMPLE.test:443/other"));
  EXPECT_FALSE(sameOpdsServerOrigin("https://example.test/opds", "http://example.test/opds"));
  EXPECT_FALSE(sameOpdsServerOrigin("https://example.test/opds", "https://other.test/opds"));
}

TEST(OpdsServerStoreTest, InvalidStoredHeaderDoesNotEraseOtherServerSettings) {
  Storage.reset();
  auto& store = OPDS_STORE;
  store.release();
  store.loadFromFile();
  JsonDocument disk;
  auto server = disk["servers"].to<JsonArray>().add<JsonObject>();
  server["name"] = "Library";
  server["url"] = "https://library.test/opds";
  auto headers = server["headers"].to<JsonArray>();
  auto oversized = headers.add<JsonObject>();
  oversized["name"] = "X-Large";
  oversized["value_obf"] = "~" + std::string(160, 'x');
  auto valid = headers.add<JsonObject>();
  valid["name"] = "X-Token";
  valid["value_obf"] = "~test";
  ASSERT_TRUE(store.fromJson(disk.as<JsonVariantConst>()));
  const auto* restored = store.getServer(0);
  ASSERT_NE(restored, nullptr);
  EXPECT_EQ(restored->name, "Library");
  EXPECT_TRUE(restored->customHeaders[0].name.empty());
  EXPECT_EQ(restored->customHeaders[1].value, "test");
  auto copy = *restored;
  EXPECT_FALSE(copy.setCustomHeader(0, HttpHeader{"x-token", "duplicate"}));
}
