#pragma once
#include <string_view>
namespace FsHelpers {
inline bool hasJpgExtension(std::string_view path) { return path.ends_with(".jpg") || path.ends_with(".jpeg"); }
}
