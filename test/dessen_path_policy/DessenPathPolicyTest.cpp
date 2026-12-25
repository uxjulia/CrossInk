#include <gtest/gtest.h>

#include "../../src/util/DessenPathPolicy.h"
TEST(DessenPathPolicy, RejectsProtectedAndAmbiguousFatPaths) {
  using dessenpath::allowed;
  constexpr std::string_view app = "/.crosspoint/plugins/launcher";
  EXPECT_TRUE(allowed("/Books/read.epub", app, false));
  EXPECT_TRUE(allowed("/Books/download.epub", app, true));
  EXPECT_TRUE(allowed("/.crosspoint/plugins/launcher/data", app, true));
  EXPECT_TRUE(allowed("/.crosspoint/plugins/launcher", app, false));
  EXPECT_TRUE(allowed("/", app, false));
  EXPECT_FALSE(allowed("/", app, true));
  for (const char* path :
       {"/.crossink/reading-stats-v1", "/.crosspoint/settings.json", "/.crossink/wifi.json",
        "/.Crosspoint/xfer/previous", "/CROSSP~1/wifi.json", "/.crosspoint./settings.json",
        "/Books/../.crosspoint/settings.json", "/.crosspoint//settings.json", "/ .crosspoint/wifi.json",
        "/Books/.. /wifi.json", "/.crosspoint/plugins/other/token.json", "/.crosspoint/plugins/launcher-other/data",
        "/.plugins/other/data", "/System Volume Information/data", "/XTCache/book", "relative/file", "/Books\\foo",
        "/Books/./file", "/Books/file."}) {
    EXPECT_FALSE(allowed(path, app, false));
    EXPECT_FALSE(allowed(path, app, true));
  }
  for (const char* path : {"/.crosspoint/plugins/launcher/manifest.json", "/.crosspoint/plugins/launcher/app.bin",
                           "/.crosspoint/plugins/launcher/device.json", "/.crosspoint/plugins/launcher/.installing"}) {
    EXPECT_FALSE(allowed(path, app, true));
  }
}
