#include <HalStorage.h>
#include <SecureHttpClient.h>
#include <WiFi.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "WifiCredentialStore.h"
#include "util/PluginEventOutbox.h"
#include "util/PluginEvents.h"
#include "util/PluginHttp.h"
#include "util/PluginLocations.h"

uint32_t millis() { return freeink::fakeNow; }
void delay(uint32_t ms) { freeink::fakeNow += ms; }

namespace PluginLocations {
std::vector<Entry> entries;
unsigned scans = 0;
std::vector<Entry> scanPlugins() {
  ++scans;
  return entries;
}
std::string findPluginDir(const char*) { return {}; }
}  // namespace PluginLocations

namespace PluginEventOutbox {
// Cases seed fixed outbox bytes to verify event IDs and order. Appends have
// dedicated coverage in PluginEventOutboxTest.
bool append(const char*, const char*, size_t) { return false; }
}  // namespace PluginEventOutbox

namespace {
using freeink::SecureHttpClient;
const std::string oneSleep = "{\"e\":\"sleep.enter\",\"id\":\"sleep1\",\"ts\":1}\n";
const std::string twoSleep = "{\"e\":\"sleep.enter\",\"id\":\"sleep2\",\"ts\":2}\n";
const std::string oneConnect = "{\"e\":\"reader.exit\",\"id\":\"exit1\",\"ts\":1}\n";
const std::string twoConnect = "{\"e\":\"reader.exit\",\"id\":\"exit2\",\"ts\":2}\n";
const std::string nonConnect = "{\"e\":\"reader.open\",\"id\":\"open1\",\"ts\":1}\n";
const std::string manifest = R"({
  "events": {
    "sleep.enter":{"request":{"url":"https://example.test/{event.id}"}},
    "reader.exit":{"connect":true,"request":{"url":"https://example.test/{event.id}"}},
    "reader.open":{"request":{"url":"https://example.test/{event.id}"}}
  }
})";
const std::string grant = R"({
  "token":{"file":"token.json"},
  "auth":{"type":"password","request":{"url":"https://example.test/auth"}},
  "events":{
    "sleep.enter":{"request":{"url":"https://example.test/{event.id}"}},
    "reader.exit":{"connect":true,"request":{"url":"https://example.test/{event.id}"}}
  }
})";
const std::string download = R"({"events":{"sleep.enter":{"download":{
  "url":"https://example.test/frame","dest":"/frame.dat"
}}}})";

std::string queuePath(const std::string& name) { return "/plugins/" + name + "/events.jsonl"; }

void add(const std::string& name, const std::string& deviceJson, const std::string& outbox) {
  const std::string dir = "/plugins/" + name;
  PluginLocations::entries.push_back({name, dir, false, true, false});
  Storage.files[dir + "/device.json"] = deviceJson;
  Storage.files[queuePath(name)] = outbox;
}

class PluginSleepBudget : public testing::Test {
  void SetUp() override {
    Storage.files.clear();
    PluginLocations::entries.clear();
    pluginevents::refreshSubscriptions();
    freeink::fakeNow = 0;
    SecureHttpClient::sends = 0;
    SecureHttpClient::sent.clear();
    SecureHttpClient::timeouts.clear();
    SecureHttpClient::beginDelayMs = 0;
    SecureHttpClient::connectPollsAbort = true;
    SecureHttpClient::aborted = false;
    SecureHttpClient::replies.assign(8, {200, "", 1});
    WiFi = {};
    WIFI_STORE = {};
  }
};

TEST_F(PluginSleepBudget, PickerRefreshReusesInstalledEntriesWithoutRescanning) {
  add("old", manifest, "");
  pluginevents::refreshSubscriptions();
  ASSERT_NE(pluginevents::subscriptionMask("old"), 0);

  PluginLocations::entries = {{"new", "/.plugins/new", false, true, false}, {"web", "/plugins/web", true, false, true}};
  Storage.files["/.plugins/new/device.json"] = manifest;
  Storage.files["/plugins/web/device.json"] = manifest;
  const unsigned before = PluginLocations::scans;
  const auto snapshot = PluginLocations::scanPlugins();
  pluginevents::refreshSubscriptions(snapshot);

  EXPECT_EQ(PluginLocations::scans, before + 1);
  EXPECT_EQ(pluginevents::subscriptionMask("old"), 0);
  EXPECT_NE(pluginevents::subscriptionMask("new"), 0);
  EXPECT_EQ(pluginevents::subscriptionMask("web"), 0);

  PluginLocations::entries.clear();
  pluginevents::refreshSubscriptions();
  EXPECT_EQ(PluginLocations::scans, before + 2);
  EXPECT_EQ(pluginevents::subscriptionMask("new"), 0);
}

TEST_F(PluginSleepBudget, ContinuesAtTheFirstUnvisitedSubscriberNextSleep) {
  const std::vector<std::string> names = {"a", "b", "c", "d", "e"};
  const auto event = [](const std::string& name) {
    return "{\"e\":\"sleep.enter\",\"id\":\"" + name + "\",\"ts\":2}\n";
  };
  for (const auto& name : names) add(name, manifest, oneSleep + event(name + "1"));

  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  ASSERT_EQ(SecureHttpClient::sent.size(), 4u);
  EXPECT_EQ(SecureHttpClient::sent.back().url, "https://example.test/d1");
  EXPECT_EQ(Storage.files[queuePath("e")], oneSleep + event("e1"));

  for (const auto& name : names) Storage.files[queuePath(name)] += event(name + "2");
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  ASSERT_EQ(SecureHttpClient::sent.size(), 8u);
  EXPECT_EQ(SecureHttpClient::sent[4].url, "https://example.test/e2");
  EXPECT_EQ(Storage.files[queuePath("e")], oneSleep + event("e1"));
  EXPECT_EQ(Storage.files[queuePath("d")], oneSleep + event("d2"));
}

TEST_F(PluginSleepBudget, TimeoutStillLetsTheNextSubscriberStartNextSleep) {
  add("a", manifest, oneSleep);
  add("b", manifest, twoSleep);
  SecureHttpClient::replies = {{200, "partial", 10000}, {200, "", 1}, {200, "", 1}};
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  ASSERT_EQ(SecureHttpClient::sent.size(), 1u);
  EXPECT_EQ(Storage.files[queuePath("a")], oneSleep);

  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  ASSERT_EQ(SecureHttpClient::sent.size(), 3u);
  EXPECT_EQ(SecureHttpClient::sent[1].url, "https://example.test/sleep2");
  EXPECT_EQ(SecureHttpClient::sent[2].url, "https://example.test/sleep1");
}

TEST_F(PluginSleepBudget, NewestSleepRunsFirstAndSharesFourSlotsWithConnect) {
  add("a", manifest, oneSleep + oneConnect + twoSleep + twoConnect + oneConnect + twoConnect + nonConnect);
  pluginevents::refreshSubscriptions();
  EXPECT_FALSE(pluginevents::deliverSleepEvents());
  ASSERT_EQ(SecureHttpClient::sent.size(), 4u);
  EXPECT_EQ(SecureHttpClient::sent[0].url, "https://example.test/sleep2");
  EXPECT_EQ(SecureHttpClient::sent[1].url, "https://example.test/exit1");
  EXPECT_EQ(SecureHttpClient::sent[2].url, "https://example.test/exit2");
  EXPECT_EQ(SecureHttpClient::sent[3].url, "https://example.test/exit1");
  EXPECT_EQ(Storage.files[queuePath("a")], oneSleep + twoConnect + nonConnect);
}

TEST_F(PluginSleepBudget, FailedRequestMintAndRetryConsumeSharedSlots) {
  add("a", grant, oneSleep + oneConnect);
  add("b", manifest, twoSleep + twoConnect);
  Storage.files["/plugins/a/token.json"] = R"({"token":"old"})";
  SecureHttpClient::replies = {
      {401, "", 1}, {200, R"({"access_token":"new"})", 1}, {200, "", 1}, {500, "", 1}, {200, "", 1}, {200, "", 1}};
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  ASSERT_EQ(SecureHttpClient::sent.size(), 4u);
  EXPECT_EQ(SecureHttpClient::sent[0].url, SecureHttpClient::sent[2].url);
  EXPECT_EQ(SecureHttpClient::sent[1].url, "https://example.test/auth");
  EXPECT_EQ(SecureHttpClient::sent[3].url, "https://example.test/sleep2");
  EXPECT_EQ(Storage.files[queuePath("a")], oneConnect);
  EXPECT_EQ(Storage.files[queuePath("b")], twoSleep + twoConnect);
  EXPECT_EQ(Storage.files["/plugins/a/token.json"], R"({"token":"new"})");
}

TEST_F(PluginSleepBudget, LastSlotCanFinishMintButCannotRetry) {
  add("a", manifest, oneSleep);
  add("b", manifest, oneSleep);
  add("c", grant, twoSleep + oneConnect);
  SecureHttpClient::replies = {
      {200, "", 1}, {200, "", 1}, {401, "", 1}, {200, R"({"access_token":"new"})", 1}, {200, "", 1}};
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  EXPECT_EQ(SecureHttpClient::sends, 4u);
  EXPECT_EQ(Storage.files["/plugins/c/token.json"], R"({"token":"new"})");
  EXPECT_EQ(Storage.files[queuePath("c")], twoSleep + oneConnect);
}

TEST_F(PluginSleepBudget, DeadlineSpansBothPassesAndMillisWrap) {
  freeink::fakeNow = UINT32_MAX - 5500;
  add("a", manifest, oneSleep + oneConnect + twoConnect);
  SecureHttpClient::replies = {{200, "", 6000}, {200, "partial", 4000}, {200, "", 1}};
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  EXPECT_EQ(SecureHttpClient::sends, 2u);
  EXPECT_EQ(SecureHttpClient::timeouts, (std::vector<uint32_t>{10000, 4000}));
  EXPECT_EQ(Storage.files[queuePath("a")], oneConnect + twoConnect);
}

TEST_F(PluginSleepBudget, CancelledDownloadKeepsPreviousFileAndQueuedId) {
  add("a", download, oneSleep);
  Storage.files["/frame.dat"] = "previous";
  SecureHttpClient::replies = {{200, "partial replacement", 10000}, {200, "", 1}};
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  EXPECT_EQ(Storage.files["/frame.dat"], "previous");
  EXPECT_FALSE(Storage.exists("/frame.dat.stage"));
  EXPECT_EQ(Storage.files[queuePath("a")], oneSleep);
}

TEST_F(PluginSleepBudget, CompletedDownloadMayBePublishedAfterWindow) {
  add("a", download, oneSleep);
  Storage.files["/frame.dat"] = "previous";
  SecureHttpClient::replies = {{200, "complete", 1, 10000}};
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  EXPECT_EQ(Storage.files["/frame.dat"], "complete");
  EXPECT_FALSE(Storage.exists(queuePath("a").c_str()));
}

TEST_F(PluginSleepBudget, DeadlineAfterBlockingConnectSendsNothing) {
  add("a", download, oneSleep);
  SecureHttpClient::beginDelayMs = 10000;
  SecureHttpClient::connectPollsAbort = false;
  pluginevents::refreshSubscriptions();
  pluginevents::deliverSleepEvents();
  EXPECT_EQ(SecureHttpClient::sends, 0u);
  EXPECT_FALSE(Storage.exists("/frame.dat.stage"));
  EXPECT_EQ(Storage.files[queuePath("a")], oneSleep);
}

TEST_F(PluginSleepBudget, ForegroundReplayStillAllowsAuthBeyondFourOperations) {
  add("a", grant, oneSleep + oneConnect + twoConnect + twoSleep);
  SecureHttpClient::replies = {{401, "", 1},    {200, R"({"access_token":"new"})", 1},
                               {200, "", 1},    {200, "", 5000},
                               {200, "", 5000}, {200, "", 5000}};
  pluginevents::refreshSubscriptions();
  pluginevents::drain(nullptr, 4);
  EXPECT_EQ(SecureHttpClient::sends, 6u);
  EXPECT_FALSE(Storage.exists(queuePath("a").c_str()));
}

TEST_F(PluginSleepBudget, FailedJoinDoesNotSpendBudgetOrRemoveQueuedEvent) {
  add("a", manifest, oneSleep);
  WiFi.connected = false;
  WIFI_STORE.hasCredential = true;
  pluginevents::refreshSubscriptions();
  EXPECT_TRUE(pluginevents::deliverSleepEvents());
  EXPECT_EQ(freeink::fakeNow, 10000u);
  EXPECT_EQ(SecureHttpClient::sends, 0u);
  EXPECT_EQ(Storage.files[queuePath("a")], oneSleep);
}
}  // namespace
