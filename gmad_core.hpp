#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace gmad {
struct Error : std::runtime_error {
    using std::runtime_error::runtime_error;
};
struct Cancelled {};

struct Entry {
    std::string path;
    int64_t size = 0;
    uint32_t crc = 0;
};

struct Info {
    int version = 0;
    uint64_t steamid = 0;
    uint64_t timestamp = 0;
    std::string title, description, author;
    int32_t addonVersion = 0;
    std::vector<Entry> entries;
};

struct Options {
    bool sounds = true;
    bool images = true;
    bool other = true;
    bool convertPng = true;
    bool keepOriginals = false;
    bool flatten = false;
};

struct Stats {
    int extracted = 0;
    int converted = 0;
    int skipped = 0;
    int warnings = 0;
};

using LogFn = std::function<void(const std::string&)>;
using ProgressFn = std::function<void(size_t done, size_t total)>;

Stats extractGma(const std::filesystem::path& gma, const std::filesystem::path& outDir,
                 const Options& opts, const LogFn& log, const ProgressFn& progress = nullptr,
                 const std::atomic<bool>* cancel = nullptr);

Stats processInput(const std::filesystem::path& in, const std::filesystem::path& outParent,
                   const Options& opts, const LogFn& log, const ProgressFn& progress = nullptr,
                   const std::atomic<bool>* cancel = nullptr);

Info readInfo(const std::filesystem::path& gma);

bool convertToPng(const std::vector<uint8_t>& data, const std::string& ext,
                  std::vector<uint8_t>& png, std::string& err);

int runCli(const std::vector<std::string>& args, const LogFn& out);

std::string toUtf8(const std::filesystem::path& p);
std::filesystem::path fromUtf8(const std::string& s);
}
