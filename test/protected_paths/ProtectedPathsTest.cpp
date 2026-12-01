#include <gtest/gtest.h>

#include "network/ProtectedPaths.h"

using protectedpaths::isPluginPath;
using protectedpaths::isSensitivePath;

TEST(ProtectedPaths, CredentialStoresAreSensitive) {
  EXPECT_TRUE(isSensitivePath("/.crossink/wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crossink/opds.json"));
  EXPECT_TRUE(isSensitivePath("/.crossink/koreader.json"));
  EXPECT_TRUE(isSensitivePath("/.crossink/wifi.json.tmp"));
  EXPECT_TRUE(isSensitivePath("/.crossink/WIFI.json"));
}

TEST(ProtectedPaths, SpellingVariantsCannotDodgeTheMatch) {
  EXPECT_TRUE(isSensitivePath("/.crossink/./wifi.json"));
  EXPECT_TRUE(isSensitivePath("//.crossink//wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crossink/plugins/../wifi.json"));
  EXPECT_TRUE(isSensitivePath(".crossink/opds.json"));
}

TEST(ProtectedPaths, NamesSdFatWouldTrimOrAliasStillMatch) {
  EXPECT_TRUE(isSensitivePath("/.crossink/wifi.json."));
  EXPECT_TRUE(isSensitivePath("/.crossink./wifi.json"));
  EXPECT_TRUE(isSensitivePath("/ .crossink/ wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crossink ./opds.json"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1/wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crossink/WIFI~1.JSO"));
  EXPECT_FALSE(isSensitivePath("/Books/Photos/IMG~1.JPG"));  // too deep to reach a store
  EXPECT_FALSE(isSensitivePath("/Books/a~b.epub"));
}

TEST(ProtectedPaths, EverythingElseStaysReachable) {
  EXPECT_FALSE(isSensitivePath("/.crossink/recent.json"));
  EXPECT_FALSE(isSensitivePath("/.crossink/library.idx"));
  EXPECT_FALSE(isSensitivePath("/.crossink/month-wallpaper.json"));
  EXPECT_FALSE(isSensitivePath("/.fonts/Noto/Noto_14.cpfont"));
  EXPECT_FALSE(isSensitivePath("/Books/wifi.json"));
}

TEST(ProtectedPaths, PluginPathRules) {
  EXPECT_FALSE(isPluginPath("/.crossink/plugins/../wifi.json"));
  EXPECT_FALSE(isPluginPath("/.crossink/./koreader.json"));
  EXPECT_FALSE(isPluginPath("relative/path"));
  EXPECT_FALSE(isPluginPath("/"));
  EXPECT_TRUE(isPluginPath("/.crossink/month-wallpaper.json"));
  EXPECT_TRUE(isPluginPath("/Books/new.epub"));
}

TEST(ProtectedPaths, LegacyStoresAndDirectoryMutationsStayProtected) {
  EXPECT_TRUE(isSensitivePath("/.crossink/wifi.bin.bak"));
  EXPECT_TRUE(isSensitivePath("/.crossink/plugin-install.txt.part"));
  EXPECT_FALSE(isSensitivePath("/.crossink"));  // still browse other hidden files
  EXPECT_TRUE(isSensitivePath("/.crossink", true));
  EXPECT_TRUE(isSensitivePath("/.crossink/.", true));
  EXPECT_FALSE(isSensitivePath("/.crossink/plugins", true));
  EXPECT_FALSE(isPluginPath(std::string("/books/new.epub\0/other", 22)));
  EXPECT_FALSE(isPluginPath("/books\\..\\.crossink\\wifi.json"));
}

TEST(ProtectedPaths, LegacySettingsAndHashedFatAliasesStayProtected) {
  for (const char* name : {"/.crossink/settings.json", "/.crossink/settings.json.bak", "/.crossink/settings.bin.tmp",
                           "/.crossink/crossink-settings.json.davold", "/CRO~A123/wifi.json", "/cro~fabc/opds.json",
                           "/.crossink/SET~ABCD.JSO"}) {
    EXPECT_TRUE(isSensitivePath(name)) << name;
    EXPECT_FALSE(isPluginPath(name)) << name;
  }
  EXPECT_FALSE(isSensitivePath("/Books/a~b.epub"));
  EXPECT_FALSE(isSensitivePath("/Books/Photos/CRO~A123.JPG"));
}

TEST(ProtectedPaths, OriginalStorageRemainsPrivateAfterImport) {
  for (const char* name : {"/.crosspoint", "/.crosspoint/progress.bin", "/books/../.CrossPoint/wifi.json",
                           "/ .CrOsSpOiNt. /bookmarks", "/CROSSP~1", "/.crossink/.storage-v1.part"}) {
    EXPECT_TRUE(isSensitivePath(name)) << name;
    EXPECT_FALSE(isPluginPath(name)) << name;
  }
  EXPECT_FALSE(isSensitivePath("/.crosspoint-reader/book.epub"));
}

TEST(ProtectedPaths, SerialFileAccessKeepsTransferAndMigrationStatePrivate) {
  EXPECT_TRUE(isSensitivePath("/.crossink/xfer/previous", false, true));
  EXPECT_TRUE(isSensitivePath("/.crossink/usb-upload.tmp", false, true));
  EXPECT_TRUE(isSensitivePath("/.crossink/.storage-v1.part", false, true));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/state.json", false, true));
  EXPECT_FALSE(isSensitivePath("/.crossink/crossink-settings.json", false, true));
}
