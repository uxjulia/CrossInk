#include <gtest/gtest.h>

#include <cstring>

#include "FontManifestReader.h"

TEST(FontManifestReader, RevisitsOnlyRootFamiliesAcrossBufferBoundaries) {
  HalFile file;
  file.setContents(R"({"unknown":{"families":[{}]},"padding":")" + std::string(520, 'x') +
                   R"(","famili\u0065s":[{"name":"A,]"},{"name":"B"}],"version":1})");
  FontManifestReader reader(file);
  ASSERT_FALSE(reader.locateFamilies());
  JsonDocument family, filter;
  filter["name"] = true;
  for (int pass = 0; pass < 2; ++pass) {
    ASSERT_TRUE(reader.rewindFamilies());
    for (const char* name : {"A,]", "B"}) {
      ASSERT_FALSE(reader.nextFamily(family, filter));
      EXPECT_STREQ(name, family["name"].as<const char*>());
    }
    ASSERT_FALSE(reader.nextFamily(family, filter));
    EXPECT_TRUE(family.isNull());
  }
}

TEST(FontManifestReader, RejectsTruncatedArrayAfterValidFamily) {
  HalFile file;
  file.setContents(R"({"families":[{"name":"A"},)");
  FontManifestReader reader(file);
  ASSERT_FALSE(reader.locateFamilies());
  JsonDocument family, filter;
  filter["name"] = true;
  ASSERT_FALSE(reader.nextFamily(family, filter));
  EXPECT_TRUE(reader.nextFamily(family, filter));
}

TEST(FontManifestReader, HeaderAtEndAndFilteredFamiliesAcrossTwoOpens) {
  const char* catalog = R"({"families":[{"name":"Bitter","languages":"Latin","files":[)"
                        R"({"name":"Bitter_12.cpfont","size":15000,"crc32":4294967295,"ignored":"metadata"},)"
                        R"({"name":"Bitter_18.cpfont","size":18000,"crc32":0}],"styles":["regular"]}],)"
                        R"("unknown":"separator, ]","version":1,"baseUrl":"https://example.com/"})";
  for (int open = 0; open < 2; ++open) {
    HalFile file;
    file.setContents(catalog);
    FontManifestReader reader(file);

    JsonDocument header, headerFilter;
    headerFilter["version"] = true;
    headerFilter["baseUrl"] = true;
    ASSERT_FALSE(deserializeJson(header, reader, DeserializationOption::Filter(headerFilter)));
    EXPECT_TRUE(header["families"].isNull());
    EXPECT_EQ(header["version"].as<int>(), 1);
    EXPECT_STREQ(header["baseUrl"].as<const char*>(), "https://example.com/");
    ASSERT_FALSE(reader.locateFamilies());

    JsonDocument family, filter;
    filter["name"] = true;
    filter["languages"] = true;
    filter["files"][0]["name"] = true;
    filter["files"][0]["size"] = true;
    filter["files"][0]["crc32"] = true;
    for (int pass = 0; pass < 2; ++pass) {
      ASSERT_TRUE(reader.rewindFamilies());
      ASSERT_FALSE(reader.nextFamily(family, filter));
      EXPECT_STREQ(family["name"].as<const char*>(), "Bitter");
      EXPECT_STREQ(family["languages"].as<const char*>(), "Latin");
      EXPECT_TRUE(family["styles"].isNull());
      ASSERT_EQ(family["files"].size(), 2u);
      EXPECT_EQ(family["files"][0]["crc32"].as<uint32_t>(), 4294967295u);
      EXPECT_TRUE(family["files"][0]["ignored"].isNull());
      EXPECT_STREQ(family["files"][1]["name"].as<const char*>(), "Bitter_18.cpfont");
      ASSERT_FALSE(reader.nextFamily(family, filter));
      EXPECT_TRUE(family.isNull());
    }
  }
}

TEST(FontManifestReader, RequiresARootArrayAndAcceptsEmptyCatalog) {
  for (const char* input : {R"({"other":{"families":[]}})", R"({"families":{}})", R"({"families":[ ]})"}) {
    HalFile file;
    file.setContents(input);
    FontManifestReader reader(file);
    JsonDocument family, filter;
    EXPECT_FALSE(reader.rewindFamilies());
    EXPECT_TRUE(reader.nextFamily(family, filter));
    const bool isEmptyArray = std::strstr(input, "[ ]") != nullptr;
    EXPECT_EQ(!reader.locateFamilies(), isEmptyArray);
    if (isEmptyArray) {
      ASSERT_FALSE(reader.nextFamily(family, filter));
      EXPECT_TRUE(family.isNull());
    }
  }
}
