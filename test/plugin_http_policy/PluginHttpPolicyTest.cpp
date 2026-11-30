#include <gtest/gtest.h>

#include "util/PluginCatalogListPolicy.h"
#include "util/PluginHttpPolicy.h"
#include "util/UrlUtils.h"

TEST(PluginHttpPolicy, CredentialsStayAtTheirConfiguredOrigin) {
  EXPECT_TRUE(pluginhttp::sameOrigin("https://CAT.example/books", "https://cat.example:443/next"));
  EXPECT_FALSE(pluginhttp::sameOrigin("https://cat.example/books", "http://cat.example/next"));
  EXPECT_FALSE(pluginhttp::sameOrigin("https://cat.example/books", "https://cdn.example/file"));
  EXPECT_FALSE(pluginhttp::sameOrigin("https://cat.example/books", "https://cat.example:444/next"));
  EXPECT_FALSE(pluginhttp::sameOrigin("{url}", "https://cat.example/next"));
}
TEST(PluginHttpPolicy, FeedControlledAuthoritiesUseTheBrowseOrigin) {
  const std::string browse = "https://catalog.test/api";
  for (const auto* tpl : {"{url}", "https://{id}/resolve", "https://catalog.test:{title}/api"}) {
    EXPECT_TRUE(pluginhttp::trustedDownloadTarget(tpl, browse, "https://catalog.test:443/book"));
    for (const auto* target : {"https://cdn.test/file", "http://catalog.test/file", "https://catalog.test:444/file",
                               "https://catalog.test@cdn.test/file"})
      EXPECT_FALSE(pluginhttp::trustedDownloadTarget(tpl, browse, target));
  }
  EXPECT_TRUE(pluginhttp::trustedDownloadTarget("https://api.test/lookup/{url}", browse, "https://api.test/lookup/1"));
  EXPECT_TRUE(pluginhttp::usesSecretTemplate("/page/{token}"));
  EXPECT_TRUE(pluginhttp::usesSecretTemplate("{cfg.password}"));
  EXPECT_FALSE(pluginhttp::usesSecretTemplate("/books?page={page}"));
}
TEST(PluginHttpPolicy, RejectsHttpFramingAndRequestInjection) {
  EXPECT_TRUE(pluginhttp::validRequest("https://example.org/list?q=a%20b", "PROPFIND"));
  EXPECT_FALSE(pluginhttp::validRequest("https://example.org/\r\nHost: other", "GET"));
  EXPECT_FALSE(pluginhttp::validRequest("https://example.org", "GET\r\n"));
  EXPECT_FALSE(pluginhttp::validRequest("file:///local", "GET"));
  EXPECT_FALSE(pluginhttp::validRequest("https://user:pass@example.org", "GET"));
  EXPECT_TRUE(pluginhttp::validHeader("Authorization", "Bearer token"));
  EXPECT_FALSE(pluginhttp::validHeader("Authorization", "token\r\nHost: other"));
  EXPECT_FALSE(pluginhttp::validHeader("Content-Length", "1"));
  EXPECT_FALSE(pluginhttp::validHeader("rAnGe", "bytes=9-"));
  EXPECT_FALSE(pluginhttp::validHeader("bad:header", "value"));
}

TEST(PluginHttpPolicy, ResolvesOnlySameServerRootPaths) {
  constexpr auto origin = "https://catalog.test:8443/api/lists?session=ignored#location";
  std::string path = "/files/Book One.epub?ticket=123";
  EXPECT_TRUE(UrlUtils::resolveServerPath(path, origin));
  EXPECT_EQ(path, "https://catalog.test:8443/files/Book One.epub?ticket=123");
  for (const std::string unchanged : {"https://cdn.test/file", "//other.test/file", "/\\other.test/file", "relative"}) {
    auto value = unchanged;
    EXPECT_FALSE(UrlUtils::resolveServerPath(value, origin));
    EXPECT_EQ(value, unchanged);
  }
  path = "/catalog";
  EXPECT_FALSE(UrlUtils::resolveServerPath(path, "https://user@cat.test"));
  EXPECT_FALSE(UrlUtils::resolveServerPath(path, "ftp://cat.test"));
  EXPECT_EQ(path, "/catalog");
}

TEST(PluginHttpPolicy, OnlyMissingOrSupportedListRequirementsAreAccepted) {
  constexpr auto capabilities = "catalog.lists,catalog.server_paths";
  JsonDocument lists;
  ASSERT_FALSE(deserializeJson(lists, R"json([
    {}, {"requires":[]}, {"requires":["catalog.lists","catalog.server_paths"]},
    {"requires":["catalog.list"]}, {"requires":["catalog.server_paths","unsupported"]},
    {"requires":null}, {"requires":"catalog.lists"}, {"requires":[""]}, {"requires":[42]}
  ])json"));
  for (size_t i = 0; i < lists.size(); ++i) {
    EXPECT_EQ(plugincatalog::matchesListRequirements(lists[i]["requires"], capabilities), i < 3) << i;
  }
  JsonDocument excess;
  auto requested = excess.to<JsonArray>();
  for (int i = 0; i < 33; ++i) requested.add("catalog.lists");
  EXPECT_FALSE(plugincatalog::matchesListRequirements(excess.as<JsonVariantConst>(), capabilities));
}

TEST(PluginHttpPolicy, ListIdsAreExpandedAsDataRatherThanTemplates) {
  auto encode = [](const std::string&) { return std::string("F%2F1%7Blist_id_enc%7D"); };
  std::string query = "raw={list_id},escaped={list_id_enc},raw={list_id},other={list_id_extra}";
  plugincatalog::substituteListId(query, "F/1{list_id_enc}", encode);
  EXPECT_EQ(query, "raw=F/1{list_id_enc},escaped=F%2F1%7Blist_id_enc%7D,raw=F/1{list_id_enc},other={list_id_extra}");
  query = "{list_id_enc}{list_id}";
  plugincatalog::substituteListId(query, "", [](const std::string&) { return std::string{}; });
  EXPECT_TRUE(query.empty());
}
