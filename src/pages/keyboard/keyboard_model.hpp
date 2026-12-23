#ifndef LILYGO_UI_SETTINGS_PAGES_KEYBOARD_KEYBOARD_MODEL_HPP
#define LILYGO_UI_SETTINGS_PAGES_KEYBOARD_KEYBOARD_MODEL_HPP

#include <string>

namespace lilygo::settings {

struct KeyboardEnvironment {
    std::string driver_root;
    std::string input_method_file{};
    std::string pinyin_dictionary{};
    static KeyboardEnvironment from_process_environment();
};

enum class KeyboardAvailability { unavailable, read_only, ready };

class KeyboardModel {
public:
    explicit KeyboardModel(KeyboardEnvironment environment = KeyboardEnvironment::from_process_environment());
    void refresh();
    [[nodiscard]] bool set_strength(int percent);
    [[nodiscard]] bool set_pinyin(bool selected);
    [[nodiscard]] bool pinyin_available() const noexcept { return pinyin_available_; }
    [[nodiscard]] bool pinyin_selected() const noexcept { return pinyin_selected_; }
    [[nodiscard]] int strength() const noexcept;
    [[nodiscard]] KeyboardAvailability availability() const noexcept;

private:
    void refresh_input_method();
    KeyboardEnvironment environment_;
    bool pinyin_available_ = false;
    bool pinyin_selected_ = false;
    std::string strength_path_;
    int strength_                      = 0;
    KeyboardAvailability availability_ = KeyboardAvailability::unavailable;
};

}  // namespace lilygo::settings

#endif
