#include "common.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <cstdlib>
#include <sys/stat.h>
namespace lfx {
static std::string g_dataDir;
void setDataDir(const std::string& d) { g_dataDir = d; if (!g_dataDir.empty() && g_dataDir.back() != '/' && g_dataDir.back() != '\\') g_dataDir += "/"; }
std::string dataPath(const std::string& rel) {
  if (!g_dataDir.empty()) return g_dataDir + rel;
  static std::string base;
  if (base.empty()) {
#ifdef _WIN32
    char buf[MAX_PATH]; GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string p(buf); p = p.substr(0, p.find_last_of("\\/") + 1);
    base = p + "data/";
    DWORD attr = GetFileAttributesA(base.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) base = p + "../data/";
#else
    const char* e = std::getenv("LFX_DATA"); base = e ? std::string(e) + "/" : std::string("data/");
#endif
  }
  return base + rel;
}
std::string userPath(const std::string& rel) {
  static std::string base;
  if (base.empty()) {
#ifdef _WIN32
    const char* la = std::getenv("LOCALAPPDATA");
    if (la && *la) {
      base = std::string(la) + "\\LakeEffectRegatta\\";
      CreateDirectoryA(base.c_str(), nullptr);
      // carry over settings/ghosts saved next to the exe by v1.0 (portable copies)
      std::string oldS = dataPath("settings.json"), newS = base + "settings.json";
      if (GetFileAttributesA(newS.c_str()) == INVALID_FILE_ATTRIBUTES) CopyFileA(oldS.c_str(), newS.c_str(), TRUE);
    } else base = dataPath("");
    CreateDirectoryA((base + "ghosts").c_str(), nullptr);
#else
    base = dataPath("");
    mkdir((base + "ghosts").c_str(), 0755);
#endif
  }
  return base + rel;
}
}  // namespace lfx
