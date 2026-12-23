#ifndef LILYGO_UI_SETTINGS_DOMAIN_SETTINGS_COMMAND_RUNNER_HPP
#define LILYGO_UI_SETTINGS_DOMAIN_SETTINGS_COMMAND_RUNNER_HPP

#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <sys/types.h>

namespace lilygo::settings {

enum class SettingsCommand {
    none,
    wifi_scan,
    wifi_radio_sync,
    wifi_sync,
    wifi_profiles,
    wifi_profile,
    wifi_details,
    wifi_details_profile,
    wifi_forget,
    wifi_connect,
    wifi_disconnect,
    wifi_power,
    bluetooth_scan,
    bluetooth_devices,
    bluetooth_paired_devices,
    bluetooth_dbus_devices,
    bluetooth_info,
    bluetooth_sync,
    bluetooth_pair,
    bluetooth_verify_pair,
    bluetooth_trust,
    bluetooth_connect,
    bluetooth_reconnect,
    bluetooth_verify_connection,
    bluetooth_disconnect,
    bluetooth_verify_disconnect,
    bluetooth_forget,
    bluetooth_verify_forget,
    bluetooth_rediscover,
    bluetooth_unblock,
    bluetooth_unblock_admin,
    bluetooth_power,
    bluetooth_verify_power,
    ethernet_refresh,
    ethernet_profile_lookup,
    ethernet_modify,
    ethernet_up,
    sharing_sync,
    sharing_power,
    serial_console_sync,
    serial_console_change,
    sharing_reboot,
    battery_control,
};

[[nodiscard]] bool settings_command_is_background(SettingsCommand command) noexcept;

struct SettingsCommandResult {
    SettingsCommand command = SettingsCommand::none;
    bool success            = false;
    std::string output;
};

class SettingsCommandRunner {
public:
    SettingsCommandRunner() = default;
    ~SettingsCommandRunner();

    SettingsCommandRunner(const SettingsCommandRunner &)            = delete;
    SettingsCommandRunner &operator=(const SettingsCommandRunner &) = delete;
    SettingsCommandRunner(SettingsCommandRunner &&)                 = delete;
    SettingsCommandRunner &operator=(SettingsCommandRunner &&)      = delete;

    [[nodiscard]] bool start(SettingsCommand command, const std::vector<std::string> &arguments,
                             std::string_view standard_input   = {},
                             std::chrono::milliseconds timeout = std::chrono::seconds(30));
    [[nodiscard]] std::optional<SettingsCommandResult> poll();
    void stop() noexcept;

    [[nodiscard]] bool busy() const noexcept;
    [[nodiscard]] SettingsCommand active_command() const noexcept;

private:
    [[nodiscard]] std::string read_output() const;
    void reset() noexcept;

    pid_t pid_               = 0;
    SettingsCommand command_ = SettingsCommand::none;
    std::string output_path_;
    std::chrono::steady_clock::time_point deadline_{};
};

}  // namespace lilygo::settings

#endif
