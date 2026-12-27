#pragma once
#include <filesystem>
namespace motorsport {
// VISE's native reload loader creates plugins/.vise-hot/<name>.<generation>.<pid>.asi.
// Resolve data and title paths relative to the original plugin location.
[[nodiscard]] std::filesystem::path plugin_install_path(const std::filesystem::path& module_path);
[[nodiscard]] bool verified_title_file(const std::filesystem::path& plugin_path) noexcept;
}
