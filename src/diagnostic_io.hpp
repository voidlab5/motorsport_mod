#pragma once
#include <filesystem>
#include <string>
#include <string_view>
namespace motorsport::diagnostic_io {
// No disk I/O or Windows file queries in the game callback. Marker values
// are cached on the worker; stale or failed snapshots fail closed.
bool start(const std::filesystem::path&) noexcept;
void stop() noexcept;
bool present(std::wstring_view name) noexcept;
bool failed() noexcept;
std::string manual_request() noexcept;
// parts-test-request.txt while enable-parts-probe is there, else empty.
std::string parts_request() noexcept;
// shop-test-request.txt while enable-shop-test is there, else empty.
std::string shop_request() noexcept;
// The garage file. True, with its text, whenever someone else has changed it
// since the version the caller holds; the mod's own writes do not count. The
// text is empty once the file is gone, and "?" for one too large to take in.
inline constexpr std::wstring_view watched_name=L"garage-v1.txt";
inline constexpr size_t watched_limit=1048576;
bool watched_changed(uint64_t& version,std::string& text) noexcept;
bool replace(const std::filesystem::path&,std::string) noexcept;
bool append(const std::filesystem::path&,std::string) noexcept;
}

