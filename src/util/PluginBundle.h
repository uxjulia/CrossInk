#pragma once
#include <StoragePaths.h>

#include <string>

// A bundle is assembled beside its destination, retaining plugin configuration
// already in that folder. The small journal permits recovery after power loss.
namespace PluginBundle {
inline constexpr char JOURNAL[] = CROSSINK_STORAGE_ROOT "/plugin-install.txt";
using Cancel = bool (*)(void*);
std::string backupPath(const std::string& destination);
std::string stagingPath(const std::string& destination);
bool recoverPending();
bool prepare(const std::string& destination, Cancel cancel, void* context);
bool publish(const std::string& destination);
void discard(const std::string& destination);
}  // namespace PluginBundle
