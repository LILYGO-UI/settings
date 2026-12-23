#include "pages/keyboard/keyboard_model.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <unistd.h>

namespace lilygo::settings {
namespace {

std::optional<int> read_strength(const std::string &path)
{
    std::ifstream input(path);
    int value = 0;
    if (!(input >> value) || value < 0 || value > 100) return std::nullopt;
    input >> std::ws;
    if (!input.eof()) return std::nullopt;
    return value;
}

}  // namespace

KeyboardEnvironment KeyboardEnvironment::from_process_environment()
{
    const char *root = std::getenv("LILYGO_UI_HAPTICS_DRIVER_DIR");
    const char *xdg = std::getenv("XDG_CONFIG_HOME");
    const char *home = std::getenv("HOME");
    const char *dict = std::getenv("LILYGO_UI_PINYIN_DICTIONARY");
    std::filesystem::path dir;
    if (xdg && xdg[0] == '/') dir = xdg;
    else if (home && home[0] == '/') dir = std::filesystem::path(home) / ".config";
    return {root ? root : "", dir.empty() ? "" : (dir / "lilygo-ui/input-method").string(),
            dict && *dict ? dict : "/usr/share/lilygo-ui/input-methods/pinyin-v1.tsv"};
}

KeyboardModel::KeyboardModel(KeyboardEnvironment environment) : environment_(std::move(environment))
{
}

void KeyboardModel::refresh()
{
    refresh_input_method();
    strength_path_.clear();
    availability_ = KeyboardAvailability::unavailable;
    std::error_code error;
    std::vector<std::string> roots;
    if (!environment_.driver_root.empty()) roots.push_back(environment_.driver_root);
    // Keep compatibility with both the current module name and older images.
    roots.emplace_back("/sys/bus/i2c/drivers/drv260x-haptics");
    roots.emplace_back("/sys/bus/i2c/drivers/drv260x");
    roots.emplace_back("/sys/bus/i2c/devices");
    std::vector<std::string> paths;
    for (const auto &root : roots) {
        error.clear();
        for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
            paths.push_back((it->path() / "keyboard_feedback_strength").string());
        }
    }
    std::sort(paths.begin(), paths.end());
    for (const auto &path : paths) {
        const auto value = read_strength(path);
        if (!value) continue;
        strength_path_ = path;
        strength_      = *value;
        availability_ = access(path.c_str(), W_OK) == 0 ? KeyboardAvailability::ready : KeyboardAvailability::read_only;
        return;
    }
}

void KeyboardModel::refresh_input_method()
{
    std::ifstream dictionary(environment_.pinyin_dictionary);
    std::string header;
    pinyin_available_ = std::getline(dictionary, header) && header == "LILYGO_PINYIN_1" && dictionary.peek() != EOF;
    std::ifstream setting(environment_.input_method_file);
    std::string method;
    pinyin_selected_ = std::getline(setting, method) && method == "pinyin";
}

bool KeyboardModel::set_pinyin(bool selected)
{
    refresh_input_method();
    const auto &path = environment_.input_method_file;
    if (path.empty() || (selected && !pinyin_available_)) return false;
    std::error_code error;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), error);
    if (error) return false;
    std::string temp = path + ".XXXXXX";
    const int fd = mkstemp(temp.data());
    if (fd < 0) return false;
    const std::string value = selected ? "pinyin\n" : "direct\n";
    ssize_t written;
    do { written = write(fd, value.data(), value.size()); } while (written < 0 && errno == EINTR);
    const bool closed = close(fd) == 0;
    if (!closed || written != static_cast<ssize_t>(value.size()) || rename(temp.c_str(), path.c_str()) != 0) {
        unlink(temp.c_str());
        return false;
    }
    pinyin_selected_ = selected;
    return true;
}

bool KeyboardModel::set_strength(int percent)
{
    if (percent < 0 || percent > 100) return false;
    refresh();
    if (availability_ != KeyboardAvailability::ready) return false;

    // Never create a missing attribute: only the driver can provide this ABI.
    const int fd = open(strength_path_.c_str(), O_WRONLY | O_CLOEXEC | O_TRUNC);
    if (fd < 0) return false;
    const std::string value = std::to_string(percent) + "\n";
    ssize_t written;
    do {
        written = write(fd, value.data(), value.size());
    } while (written < 0 && errno == EINTR);
    const int closed   = close(fd);
    const bool success = written == static_cast<ssize_t>(value.size()) && closed == 0;
    refresh();
    return success && availability_ != KeyboardAvailability::unavailable && strength_ == percent;
}

int KeyboardModel::strength() const noexcept
{
    return strength_;
}

KeyboardAvailability KeyboardModel::availability() const noexcept
{
    return availability_;
}

}  // namespace lilygo::settings
