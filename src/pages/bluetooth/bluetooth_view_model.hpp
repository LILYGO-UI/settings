#ifndef LILYGO_UI_SETTINGS_PAGES_BLUETOOTH_BLUETOOTH_VIEW_MODEL_HPP
#define LILYGO_UI_SETTINGS_PAGES_BLUETOOTH_BLUETOOTH_VIEW_MODEL_HPP

#include "components/lv_subject.hpp"
#include "domain/settings_command_runner.hpp"
#include "domain/settings_model.hpp"

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace lilygo::settings {

struct BluetoothPresentation {
    bool available       = false;
    bool enabled         = false;
    bool control_enabled = false;
    std::string status;
    std::string connecting_address;
    std::string device_status;
    bool confirming_forget = false;
    std::size_t list_generation = 0;
};

class BluetoothViewModel {
public:
    BluetoothViewModel(SettingsModel &model, SettingsCommandRunner &commands) noexcept;

    void publish();
    void refresh();
    [[nodiscard]] bool sync_controller();
    [[nodiscard]] bool resume_pending_scan();
    void cancel_pending_scan() noexcept;
    void start_continuous_scan();
    void stop_continuous_scan() noexcept;
    void scan();
    void set_enabled(bool enabled);
    void connect(std::size_t index);
    void open_device(std::size_t index);
    void close_device();
    void toggle_connection();
    void request_forget();
    void confirm_forget();
    [[nodiscard]] const BluetoothDevice *managed_device() const noexcept;
    void command_finished(const SettingsCommandResult &result);

    [[nodiscard]] const BluetoothPresentation &presentation() const noexcept;
    [[nodiscard]] const std::vector<BluetoothDevice> &devices() const noexcept;
    [[nodiscard]] lv_subject_t *revision_subject() noexcept;

private:
    enum class DeviceAction { connect, disconnect, forget };
    void start_device_action(const BluetoothDevice &device, DeviceAction action);
    [[nodiscard]] bool start(SettingsCommand command, std::vector<std::string> arguments, const char *progress,
                             std::chrono::milliseconds timeout = std::chrono::seconds(30));
    [[nodiscard]] bool start_device_listing();
    void start_link_step(SettingsCommand step);
    void finish_link(const char *status, bool success = false);
    void retry_link(SettingsCommand step);
    void verify_link(const SettingsCommandResult &result);
    void request_controller_power();
    [[nodiscard]] bool start_paired_device_listing();
    [[nodiscard]] bool start_next_device_info();
    void finish_device_listing();
    void request_next_scan();
    void clear_pending_device_info() noexcept;
    void update_list_generation() noexcept;
    [[nodiscard]] std::string derived_status() const;

    SettingsModel &model_;
    SettingsCommandRunner &commands_;
    BluetoothPresentation presentation_;
    std::string status_override_;
    bool requested_power_ = false;
    unsigned power_attempts_ = 0;
    bool scan_pending_                     = false;
    bool continuous_scan_                  = false;
    bool listing_has_link_state_ = false;
    std::string managed_address_;
    DeviceAction device_action_ = DeviceAction::connect;
    std::string target_address_;
    bool reconnect_hid_ = false;
    SettingsCommand retry_step_ = SettingsCommand::none;
    std::string last_link_error_;
    std::string last_error_address_;
    std::chrono::steady_clock::time_point error_until_{};
    std::vector<std::string> pending_info_addresses_;
    std::size_t pending_info_index_         = 0;
    std::size_t list_generation_           = 0;
    std::size_t observed_model_generation_ = 0;
    bool observed_list_state_valid_        = false;
    bool observed_available_               = false;
    bool observed_enabled_                 = false;
    components::RevisionSubject revision_;
};

}  // namespace lilygo::settings

#endif
