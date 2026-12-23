#!/usr/bin/env python3
"""Check the production static settings-row expansion without a device."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/SettingsList.cpp").read_text()
begin = source.index("namespace {")
end = source.index("}  // namespace", begin) + len("}  // namespace")
production = source[begin:end]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <utility>
#include <vector>
enum class StrId { STR_NONE_OPT, Name, A, B, Category };
enum class SettingType { TOGGLE, ENUM, ACTION, VALUE, STRING, SECTION_HEADER, SUBMENU };
enum class SettingAction { None, Example };
struct CrossPointSettings { uint8_t foo; uint16_t bar; };
struct SettingInfo {
  StrId nameId;
  SettingType type;
  uint8_t CrossPointSettings::*valuePtr = nullptr;
  uint16_t CrossPointSettings::*value16Ptr = nullptr;
  std::vector<StrId> enumValues;
  std::vector<uint8_t> enumRawValues;
  struct ValueRange { uint16_t min, max, step; };
  ValueRange valueRange{};
  SettingAction action = SettingAction::None;
  const char* key = nullptr;
  StrId category = StrId::STR_NONE_OPT;
};
using SettingVisitor = void (*)(SettingInfo&&, void*);
'''
cases = r'''
int main() {
  static constexpr SettingDef rows[] = {
    toggle(StrId::Name, &Settings::foo, "toggle", StrId::Category),
    {.name=StrId::Name, .type=SettingType::ENUM, .field=&Settings::foo,
     .labels={StrId::A, StrId::B}, .raw={2, 5}, .key="enum", .category=StrId::Category},
    value16(StrId::Name, &Settings::bar, {150, 500, 10}, "wide"),
    value(StrId::Name, &Settings::foo, {0, 100, 5}, "narrow"),
    submenu(StrId::Name, SettingAction::Example),
  };
  static_assert(validDefinitions(rows));
  static constexpr SettingDef invalid[] = {
    {.name=StrId::Name, .type=SettingType::ENUM, .field=&Settings::foo,
     .labels={StrId::A, StrId::B}, .raw={2}, .key="enum"},
  };
  static_assert(!validDefinitions(invalid));
  std::vector<SettingInfo> result;
  const auto visit = [](SettingInfo&& s, void* ctx) {
    static_cast<std::vector<SettingInfo>*>(ctx)->push_back(std::move(s));
  };
  emitDefinitions(rows, visit, &result);
  assert(result.size() == 5);
  assert(result[0].valuePtr == &Settings::foo && result[0].category == StrId::Category);
  assert(result[0].enumValues.empty());
  assert(result[1].enumValues == (std::vector<StrId>{StrId::A, StrId::B}));
  assert(result[1].enumRawValues == (std::vector<uint8_t>{2, 5}));
  assert(result[2].value16Ptr == &Settings::bar && !result[2].valuePtr);
  assert(result[2].valueRange.min == 150 && result[2].valueRange.max == 500);
  assert(result[3].valuePtr == &Settings::foo && result[3].valueRange.step == 5);
  assert(result[4].type == SettingType::SUBMENU && result[4].action == SettingAction::Example);
  assert(result[4].key == nullptr);
  // The visitor owns its expanded vectors. Editing one descriptor must never
  // mutate the static table or a later enumeration.
  result[1].enumRawValues.clear();
  result.clear();
  emitDefinitions(rows, visit, &result);
  assert(result[1].enumRawValues.size() == 2 && result[1].enumRawValues[1] == 5);
}
'''
with tempfile.TemporaryDirectory(prefix="settings-definitions-") as tmp:
    path = Path(tmp) / "test.cpp"
    path.write_text(fixture + production + cases)
    exe = Path(tmp) / "test"
    subprocess.run(["c++", "-std=c++20", str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("PASS: static settings descriptor expansion and repeat visitor isolation")
