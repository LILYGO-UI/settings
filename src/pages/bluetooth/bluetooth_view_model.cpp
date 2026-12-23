#include "pages/bluetooth/bluetooth_view_model.hpp"

#include "domain/settings_platform.hpp"

#include <chrono>
#include <string_view>

namespace lilygo::settings {
namespace {

constexpr auto background_command_timeout = std::chrono::seconds(4);
constexpr auto power_command_timeout = std::chrono::seconds(2);
constexpr unsigned max_power_attempts = 5;

bool has_output(std::string_view output)
{
    return output.find_first_not_of(" \t\r\n") != std::string_view::npos;
}

bool reports_unavailable_service(std::string_view output)
{
    return output.find("BlueZ service unavailable") != std::string_view::npos ||
           output.find("Failed to connect to bluetoothd") != std::string_view::npos;
}

bool is_scan_command(SettingsCommand command)
{
    return command == SettingsCommand::bluetooth_scan || command == SettingsCommand::bluetooth_devices ||
           command == SettingsCommand::bluetooth_paired_devices || command == SettingsCommand::bluetooth_dbus_devices ||
           command == SettingsCommand::bluetooth_info;
}

bool transient_link_error(std::string_view output)
{
    return output.find("ConnectionAttemptFailed") != std::string_view::npos ||
           output.find("le-connection-abort-by-local") != std::string_view::npos ||
           output.find("le-connection-timeout") != std::string_view::npos ||
           output.find("not available") != std::string_view::npos;
}

}  // namespace

BluetoothViewModel::BluetoothViewModel(SettingsModel &model, SettingsCommandRunner &commands) noexcept
    : model_(model), commands_(commands)
{
}

void BluetoothViewModel::publish()
{
    const std::string_view connecting =
        device_action_ == DeviceAction::connect ? std::string_view(target_address_) : std::string_view{};
    if (presentation_.connecting_address != connecting) {
        presentation_.connecting_address = connecting;
        ++list_generation_;
    }
    update_list_generation();
    const bool scan_busy = commands_.busy() && is_scan_command(commands_.active_command());
    const bool foreground_busy = commands_.busy() && !settings_command_is_background(commands_.active_command()) &&
                                 !scan_busy;
    presentation_.available = model_.bluetooth_available();
    presentation_.enabled = model_.bluetooth_on();
    // A discovery command is interruptible: keep the switch usable so the
    // user can turn Bluetooth off while the search pipeline is running.
    presentation_.control_enabled = model_.bluetooth_control_enabled() && !foreground_busy;
    presentation_.status          = status_override_.empty() ? derived_status() : status_override_;
    // A new automatic scan can start in the very same poll as a failure.
    const auto *failed = model_.bluetooth_device(last_error_address_);
    if (device_action_ == DeviceAction::connect && failed && failed->connected) error_until_ = {};
    const bool show_error =
        presentation_.enabled && !foreground_busy && std::chrono::steady_clock::now() < error_until_;
    if (show_error) presentation_.status = last_link_error_;

    const auto *device = managed_device();
    if (!presentation_.enabled || !device || (!device->paired && !device->connected)) {
        managed_address_.clear();
        presentation_.confirming_forget = false;
        presentation_.device_status.clear();
    } else {
        if (!device->paired) presentation_.confirming_forget = false;
        if (presentation_.confirming_forget)
            presentation_.device_status = "Forget this device? You'll need to pair it again.";
        else if (!target_address_.empty() || (show_error && failed == device))
            presentation_.device_status = presentation_.status;
        else
            presentation_.device_status = device->connected ? "Connected" : "Not Connected";
    }
    presentation_.list_generation = list_generation_;
    revision_.publish();
}

bool BluetoothViewModel::sync_controller()
{
    if (!model_.bluetoothctl_available() || commands_.busy()) return false;
    return commands_.start(SettingsCommand::bluetooth_sync, {model_.environment().bluetoothctl, "show"}, {},
                           background_command_timeout);
}

bool BluetoothViewModel::resume_pending_scan()
{
    if (!scan_pending_ || commands_.busy()) return false;
    if (!model_.bluetoothctl_available()) {
        scan_pending_    = false;
        status_override_ = "BlueZ Is Unavailable";
        publish();
        return false;
    }
    if (model_.bluetooth_on() && model_.bluetooth_uses_service_backend()) {
        scan_pending_ = false;
        scan();
        return commands_.busy();
    }
    if (sync_controller()) return true;
    scan_pending_    = false;
    status_override_ = "Cannot Start Operation";
    publish();
    return false;
}

void BluetoothViewModel::cancel_pending_scan() noexcept
{
    scan_pending_    = false;
    continuous_scan_ = false;
    target_address_.clear();
    managed_address_.clear();
    presentation_.confirming_forget = false;
    retry_step_ = SettingsCommand::none;
    error_until_ = {};
    clear_pending_device_info();
}

void BluetoothViewModel::start_continuous_scan()
{
    error_until_ = {};
    continuous_scan_ = true;
    if (commands_.busy()) {
        scan_pending_    = true;
        status_override_ = "Preparing Bluetooth...";
        publish();
        return;
    }
    scan();
}

void BluetoothViewModel::stop_continuous_scan() noexcept
{
    continuous_scan_ = false;
    scan_pending_    = false;
    clear_pending_device_info();
    if (commands_.busy() && is_scan_command(commands_.active_command()))
        commands_.stop();
    if (!managed_address_.empty()) close_device();
}

void BluetoothViewModel::refresh()
{
    status_override_.clear();
    if (continuous_scan_) scan_pending_ = true;
    publish();
}

void BluetoothViewModel::scan()
{
    if (commands_.busy()) {
        if (settings_command_is_background(commands_.active_command())) {
            scan_pending_    = true;
            status_override_ = "Preparing Bluetooth...";
            publish();
            return;
        }
        status_override_ = "Another Operation Is In Progress";
        publish();
        return;
    }
    if (!model_.bluetooth_on()) {
        status_override_ = "Bluetooth Is Off";
        publish();
        return;
    }
    if (!model_.bluetooth_uses_service_backend()) {
        status_override_ = "BlueZ Is Unavailable";
        publish();
        return;
    }
    scan_pending_ = false;
    (void)start(SettingsCommand::bluetooth_scan, {model_.environment().bluetoothctl, "--timeout", "8", "scan", "on"},
                "Searching...");
}

void BluetoothViewModel::set_enabled(bool enabled)
{
    error_until_ = {};
    if (!enabled) {
        // Discovery is a foreground command, but it must not prevent the
        // switch from cancelling the search before powering the adapter off.
        stop_continuous_scan();
    }
    if (commands_.busy() && !settings_command_is_background(commands_.active_command())) {
        status_override_ = "Another Operation Is In Progress";
        publish();
        return;
    }
    if (!model_.bluetooth_control_enabled()) {
        status_override_ = "Cannot Change Bluetooth";
        publish();
        return;
    }

    if (model_.bluetoothctl_available() && (enabled || model_.bluetooth_uses_service_backend())) {
        requested_power_ = enabled;
        power_attempts_ = 0;
        const auto &radio = model_.bluetooth_radio();
        if (enabled && radio.available && !radio.enabled)
            (void)start(SettingsCommand::bluetooth_unblock, {model_.environment().rfkill, "unblock", "bluetooth"},
                        "Unblocking Bluetooth...", power_command_timeout);
        else
            request_controller_power();
        return;
    }

    if (commands_.busy()) commands_.stop();
    const bool rfkill_changed = model_.set_bluetooth_radio_enabled(enabled);
    model_.refresh_connectivity();
    status_override_ = rfkill_changed ? (enabled ? "On" : "Off") : "Cannot Change Bluetooth";
    publish();
}

void BluetoothViewModel::request_controller_power()
{
    ++power_attempts_;
    (void)start(SettingsCommand::bluetooth_power,
                {model_.environment().bluetoothctl, "power", requested_power_ ? "on" : "off"},
                requested_power_ ? "Turning On..." : "Turning Off...", power_command_timeout);
}

void BluetoothViewModel::connect(std::size_t index)
{
    if (index >= devices().size() || !managed_address_.empty()) return;
    const auto &device = devices()[index];
    if (device.connected)
        open_device(index);
    else
        start_device_action(device, DeviceAction::connect);
}

void BluetoothViewModel::open_device(std::size_t index)
{
    if (index >= devices().size() || !model_.bluetooth_on() || !target_address_.empty()) return;
    const auto &device = devices()[index];
    if (!device.paired && !device.connected) return;
    // Scans can reorder the list while the user is deciding or confirming.
    managed_address_                = device.address;
    presentation_.confirming_forget = false;
    publish();
}

const BluetoothDevice *BluetoothViewModel::managed_device() const noexcept
{
    return model_.bluetooth_device(managed_address_);
}

void BluetoothViewModel::close_device()
{
    managed_address_.clear();
    presentation_.confirming_forget = false;
    publish();
}

void BluetoothViewModel::toggle_connection()
{
    const auto *device = managed_device();
    if (!device || presentation_.confirming_forget) return;
    if (device->connected)
        start_device_action(*device, DeviceAction::disconnect);
    else if (device->paired)
        start_device_action(*device, DeviceAction::connect);
}

void BluetoothViewModel::request_forget()
{
    const auto *device = managed_device();
    if (!device || !device->paired || !target_address_.empty()) return;
    presentation_.confirming_forget = true;
    publish();
}

void BluetoothViewModel::confirm_forget()
{
    const auto *device = managed_device();
    if (!presentation_.confirming_forget || !device || !device->paired) return;
    presentation_.confirming_forget = false;
    start_device_action(*device, DeviceAction::forget);
}

void BluetoothViewModel::start_device_action(const BluetoothDevice &device, DeviceAction action)
{
    if (!model_.bluetooth_on() || !target_address_.empty()) return;
    if (!model_.bluetooth_uses_service_backend()) {
        status_override_ = "BlueZ Is Unavailable";
        publish();
        return;
    }
    if (commands_.busy() && is_scan_command(commands_.active_command())) {
        commands_.stop();
        clear_pending_device_info();
    }
    scan_pending_   = continuous_scan_;
    device_action_  = action;
    target_address_ = device.address;
    error_until_    = {};
    if (action == DeviceAction::disconnect)
        start_link_step(SettingsCommand::bluetooth_disconnect);
    else if (action == DeviceAction::forget)
        start_link_step(SettingsCommand::bluetooth_forget);
    else {
        reconnect_hid_ = device.paired && device.le_hid &&
                         platform::settings_command_available(model_.environment().bluetooth_dbus_helper.c_str());
        start_link_step(device.paired ? SettingsCommand::bluetooth_trust : SettingsCommand::bluetooth_pair);
    }
}

void BluetoothViewModel::start_link_step(SettingsCommand step)
{
    using namespace std::chrono_literals;
    const auto &env = model_.environment();
    const auto &address = target_address_;
    bool started = false;
    // bluetoothctl --timeout keeps even a completed one-shot command alive
    // until that timer expires. Only discovery needs a fixed observation window.
    switch (step) {
        case SettingsCommand::bluetooth_pair:
            if (platform::settings_command_available(env.bluetooth_pair_helper.c_str()))
                started = start(step, {env.bluetooth_pair_helper, env.bluetoothctl, address}, "Pairing...", 40s);
            else
                started = start(step, {env.bluetoothctl, "pair", address}, "Pairing...", 40s);
            break;
        case SettingsCommand::bluetooth_verify_pair:
        case SettingsCommand::bluetooth_verify_connection: {
            const auto *status = step == SettingsCommand::bluetooth_verify_pair ? "Verifying Pairing..." :
                                                                                  "Checking Connection...";
            if (platform::settings_command_available(env.bluetooth_dbus_helper.c_str()))
                started = start(step, {env.bluetooth_dbus_helper, "--info", address}, status, 6s);
            else
                started = start(step, {env.bluetoothctl, "info", address}, status, 6s);
            break;
        }
        case SettingsCommand::bluetooth_trust:
            started = start(step, {env.bluetoothctl, "trust", address}, "Securing Device...", 5s);
            break;
        case SettingsCommand::bluetooth_connect:
            started = start(step, {env.bluetoothctl, "connect", address}, "Connecting...", 16s);
            break;
        case SettingsCommand::bluetooth_reconnect:
            started = start(step, {env.bluetooth_dbus_helper, "--reconnect", address}, "Reconnecting...", 32s);
            break;
        case SettingsCommand::bluetooth_disconnect:
            started = start(step, {env.bluetoothctl, "disconnect", address}, "Disconnecting...", 12s);
            break;
        case SettingsCommand::bluetooth_verify_disconnect:
            started = start(step, {env.bluetoothctl, "info", address}, "Checking Connection...", 6s);
            break;
        case SettingsCommand::bluetooth_forget:
            started = start(step, {env.bluetoothctl, "remove", address}, "Forgetting Device...", 12s);
            break;
        case SettingsCommand::bluetooth_verify_forget:
            started = start(step, {env.bluetoothctl, "devices", "Paired"}, "Checking Pairing...", 6s);
            break;
        case SettingsCommand::bluetooth_rediscover:
            started = start(step, {env.bluetoothctl, "--timeout", "4", "scan", "on"}, "Retrying...", 7s);
            break;
        default:
            break;
    }
    if (!started) finish_link("Cannot Start Operation");
}

void BluetoothViewModel::finish_link(const char *status, bool success)
{
    retry_step_ = SettingsCommand::none;
    status_override_ = status;
    if (!success) {
        last_error_address_ = target_address_;
        last_link_error_ = status;
        error_until_ = std::chrono::steady_clock::now() + std::chrono::seconds(8);
    }
    target_address_.clear();
    reconnect_hid_ = false;
    publish();
}

void BluetoothViewModel::retry_link(SettingsCommand step)
{
    // Do not remove a bond or repeat rejected authentication. A recently
    // advertised LE peripheral can be rediscovered once after a lost link.
    if (retry_step_ != SettingsCommand::none) {
        finish_link("Link Lost");
        return;
    }
    retry_step_ = step;
    start_link_step(SettingsCommand::bluetooth_rediscover);
}

void BluetoothViewModel::verify_link(const SettingsCommandResult &result)
{
    const bool pairing = result.command == SettingsCommand::bluetooth_verify_pair;
    if (!result.success || !model_.update_bluetooth_device_info(target_address_, result.output, true)) {
        finish_link(pairing ? "Pairing Failed" : "Connection Failed");
        return;
    }
    const auto *device = model_.bluetooth_device(target_address_);
    if (!device || !device->paired)
        finish_link("Pairing Failed");
    else if (pairing)
        start_link_step(SettingsCommand::bluetooth_trust);
    else if (device->connected)
        finish_link("Connected", true);
    else if (result.command == SettingsCommand::bluetooth_reconnect)
        finish_link("Link Lost");
    else
        retry_link(SettingsCommand::bluetooth_connect);
}

void BluetoothViewModel::command_finished(const SettingsCommandResult &result)
{
    switch (result.command) {
        case SettingsCommand::bluetooth_scan:
            if (result.success) {
                // Some BlueZ versions report the friendly name in the scan
                // event but omit it from the subsequent `devices` listing.
                // Keep that name cached so the second command cannot erase it.
                (void)model_.update_bluetooth_devices(result.output);
                (void)start_device_listing();
            } else {
                status_override_ = "Bluetooth Search Failed";
                publish();
                request_next_scan();
            }
            break;
        case SettingsCommand::bluetooth_devices:
        case SettingsCommand::bluetooth_dbus_devices:
            if (result.command == SettingsCommand::bluetooth_dbus_devices && !result.success) {
                // Keep a graceful fallback for systems where the helper or
                // system bus is unavailable. The application still supports
                // the legacy bluetoothctl listing in that case.
                (void)start(SettingsCommand::bluetooth_devices,
                            {model_.environment().bluetoothctl, "devices"}, "Loading Devices...");
                break;
            }
            listing_has_link_state_ = result.command == SettingsCommand::bluetooth_dbus_devices;
            if (!result.success)
                status_override_ = "Bluetooth Search Failed";
            else if (!has_output(result.output)) {
                model_.clear_bluetooth_discovered_devices();
                status_override_.clear();
            } else if (!model_.update_bluetooth_devices(result.output))
                status_override_ = "Bluetooth Search Failed";

            // A discovery listing is not a bonded-device database. Refresh the
            // paired list during the page's continuous scan so devices that are
            // not advertising remain under MY DEVICES.
            if (result.success && continuous_scan_ && start_paired_device_listing()) return;
            if (result.command == SettingsCommand::bluetooth_devices && !result.success) {
                request_next_scan();
                publish();
                break;
            }
            finish_device_listing();
            break;
        case SettingsCommand::bluetooth_paired_devices:
            if (result.success && has_output(result.output)) {
                if (!model_.update_bluetooth_paired_devices(result.output))
                    status_override_ = "Bluetooth Search Failed";
            } else if (!result.success && model_.bluetooth_devices().empty()) {
                status_override_ = "Bluetooth Search Failed";
            }
            finish_device_listing();
            break;
        case SettingsCommand::bluetooth_info:
            if (pending_info_index_ < pending_info_addresses_.size()) {
                const auto address = pending_info_addresses_[pending_info_index_];
                if (result.success) (void)model_.update_bluetooth_device_info(address, result.output);
                ++pending_info_index_;
            }
            if (start_next_device_info()) return;
            clear_pending_device_info();
            status_override_ = "Devices Updated";
            publish();
            request_next_scan();
            break;
        case SettingsCommand::bluetooth_sync: {
            const bool scan_after_sync = scan_pending_ || continuous_scan_;
            scan_pending_              = scan_after_sync;
            status_override_.clear();
            if (result.output.find("No default controller available") != std::string::npos) {
                model_.mark_bluetooth_controller_unavailable();
            } else if (result.success) {
                if (!model_.update_bluetooth_controller(result.output)) {
                    model_.mark_bluetooth_service_refresh_failed();
                    status_override_ = "Bluetooth Refresh Failed";
                }
            } else if (reports_unavailable_service(result.output)) {
                model_.mark_bluetooth_service_unavailable();
            } else {
                model_.mark_bluetooth_service_refresh_failed();
                status_override_ = "Bluetooth Refresh Failed";
            }
            model_.refresh_connectivity();
            publish();
            break;
        }
        case SettingsCommand::bluetooth_pair:
            if (result.success)
                start_link_step(SettingsCommand::bluetooth_verify_pair);
            else if (transient_link_error(result.output))
                retry_link(SettingsCommand::bluetooth_pair);
            else if (result.output.find("Timeout") != std::string::npos || result.output == "Command timed out")
                finish_link("Pairing Timed Out");
            else
                finish_link("Pairing Failed");
            break;
        case SettingsCommand::bluetooth_verify_pair:
        case SettingsCommand::bluetooth_verify_connection:
        case SettingsCommand::bluetooth_reconnect:
            verify_link(result);
            break;
        case SettingsCommand::bluetooth_trust:
            if (result.success)
                start_link_step(reconnect_hid_ ? SettingsCommand::bluetooth_reconnect :
                                                SettingsCommand::bluetooth_connect);
            else
                finish_link("Trust Failed");
            break;
        case SettingsCommand::bluetooth_connect:
            if (result.success || result.output.find("AlreadyConnected") != std::string::npos ||
                result.output.find("InProgress") != std::string::npos)
                start_link_step(SettingsCommand::bluetooth_verify_connection);
            else if (transient_link_error(result.output) || result.output == "Command timed out")
                retry_link(SettingsCommand::bluetooth_connect);
            else
                finish_link("Connection Failed");
            break;
        case SettingsCommand::bluetooth_disconnect:
            if (result.success || result.output.find("org.bluez.Error.NotConnected") != std::string::npos)
                start_link_step(SettingsCommand::bluetooth_verify_disconnect);
            else
                finish_link("Disconnect Failed");
            break;
        case SettingsCommand::bluetooth_verify_disconnect: {
            const bool observed =
                result.success && model_.update_bluetooth_device_info(target_address_, result.output, true);
            const auto *device = model_.bluetooth_device(target_address_);
            if (observed && device && !device->connected)
                finish_link("Disconnected", true);
            else
                finish_link("Disconnect Failed");
            break;
        }
        case SettingsCommand::bluetooth_forget:
            if (result.success)
                start_link_step(SettingsCommand::bluetooth_verify_forget);
            else
                finish_link("Cannot Forget Device");
            break;
        case SettingsCommand::bluetooth_verify_forget:
            if (result.success && model_.confirm_bluetooth_removal(target_address_, result.output))
                finish_link("Device Forgotten", true);
            else
                finish_link("Cannot Verify Removal");
            break;
        case SettingsCommand::bluetooth_rediscover:
            if (result.success && retry_step_ != SettingsCommand::none)
                start_link_step(retry_step_);
            else
                finish_link("Link Lost");
            break;
        case SettingsCommand::bluetooth_unblock:
        case SettingsCommand::bluetooth_unblock_admin: {
            const auto &env = model_.environment();
            model_.refresh_connectivity();
            const auto &radio = model_.bluetooth_radio();
            if (radio.hardware_blocked) {
                status_override_ = "Bluetooth Is Hardware Blocked";
                publish();
            } else if (result.success && (!radio.available || radio.enabled)) {
                request_controller_power();
            } else if (!platform::settings_command_available(env.rfkill.c_str())) {
                status_override_ = "rfkill Is Missing";
                publish();
            } else if (result.command == SettingsCommand::bluetooth_unblock && !env.sudo.empty()) {
                (void)start(SettingsCommand::bluetooth_unblock_admin,
                            {env.sudo, "-n", "--", env.rfkill, "unblock", "bluetooth"},
                            "Unblocking Bluetooth...", power_command_timeout);
            } else {
                status_override_ = "Cannot Unblock Bluetooth";
                publish();
            }
            break;
        }
        case SettingsCommand::bluetooth_power:
            (void)start(SettingsCommand::bluetooth_verify_power, {model_.environment().bluetoothctl, "show"},
                        "Checking Bluetooth Power...", power_command_timeout);
            break;
        case SettingsCommand::bluetooth_verify_power: {
            const bool observed = result.success && model_.update_bluetooth_controller(result.output);
            if (!observed && result.output.find("No default controller available") != std::string::npos)
                model_.mark_bluetooth_controller_unavailable();
            model_.refresh_connectivity();
            if (observed && model_.bluetooth_controller_powered() == requested_power_ &&
                model_.bluetooth_on() == requested_power_) {
                status_override_ = "Bluetooth Updated";
                publish();
                if (requested_power_) scan();
            } else if (model_.bluetooth_radio().hardware_blocked) {
                status_override_ = "Bluetooth Is Hardware Blocked";
                publish();
            } else if (power_attempts_ < max_power_attempts) {
                // The adapter can register after rfkill returns. The UI polls each command asynchronously.
                request_controller_power();
            } else {
                status_override_ = observed ? "Cannot Change Bluetooth Power" : "BlueZ Controller Unavailable";
                publish();
            }
            break;
        }
        default:
            break;
    }
}

const BluetoothPresentation &BluetoothViewModel::presentation() const noexcept
{
    return presentation_;
}

const std::vector<BluetoothDevice> &BluetoothViewModel::devices() const noexcept
{
    return model_.bluetooth_devices();
}

lv_subject_t *BluetoothViewModel::revision_subject() noexcept
{
    return revision_.get();
}

bool BluetoothViewModel::start(SettingsCommand command, std::vector<std::string> arguments, const char *progress,
                               std::chrono::milliseconds timeout)
{
    if (commands_.busy() && settings_command_is_background(commands_.active_command())) {
        if (commands_.active_command() == SettingsCommand::bluetooth_info) clear_pending_device_info();
        commands_.stop();
    }
    if (commands_.busy()) {
        status_override_ = "Another Operation Is In Progress";
        publish();
        return false;
    }
    if (!commands_.start(command, arguments, {}, timeout)) {
        status_override_ = "Cannot Start Operation";
        publish();
        return false;
    }
    status_override_ = progress;
    publish();
    return true;
}

bool BluetoothViewModel::start_next_device_info()
{
    if (pending_info_index_ >= pending_info_addresses_.size()) return false;
    return start(SettingsCommand::bluetooth_info,
                 {model_.environment().bluetoothctl, "info", pending_info_addresses_[pending_info_index_]},
                 "Checking Devices...", background_command_timeout);
}

void BluetoothViewModel::finish_device_listing()
{
    pending_info_addresses_.clear();
    pending_info_index_ = 0;
    for (const auto &device : model_.bluetooth_devices()) {
        // Plain bluetoothctl listings omit the link state even for named devices.
        if (device.name.empty() || (continuous_scan_ && !listing_has_link_state_ && device.paired))
            pending_info_addresses_.push_back(device.address);
    }
    if (!pending_info_addresses_.empty() && start_next_device_info()) return;
    if (model_.bluetooth_devices().empty())
        status_override_ = "No Devices Found";
    else if (status_override_ != "Bluetooth Search Failed")
        status_override_ = "Devices Updated";
    publish();
    request_next_scan();
}

void BluetoothViewModel::request_next_scan()
{
    if (!continuous_scan_ || !model_.bluetooth_on() || !model_.bluetooth_uses_service_backend()) return;
    scan_pending_ = true;
}

bool BluetoothViewModel::start_paired_device_listing()
{
    const auto &environment = model_.environment();
    return start(SettingsCommand::bluetooth_paired_devices,
                 {environment.bluetoothctl, "devices", "Paired"}, "Loading My Devices...");
}

bool BluetoothViewModel::start_device_listing()
{
    const auto &environment = model_.environment();
    if (platform::settings_command_available(environment.bluetooth_dbus_helper.c_str()))
        return start(SettingsCommand::bluetooth_dbus_devices, {environment.bluetooth_dbus_helper},
                     "Loading Devices...");
    return start(SettingsCommand::bluetooth_devices, {environment.bluetoothctl, "devices"}, "Loading Devices...");
}

void BluetoothViewModel::clear_pending_device_info() noexcept
{
    pending_info_addresses_.clear();
    pending_info_index_ = 0;
}

void BluetoothViewModel::update_list_generation() noexcept
{
    const bool available               = model_.bluetooth_available();
    const bool enabled                 = model_.bluetooth_on();
    const std::size_t model_generation = model_.bluetooth_device_generation();
    if (!observed_list_state_valid_ || observed_available_ != available || observed_enabled_ != enabled ||
        observed_model_generation_ != model_generation)
        ++list_generation_;
    observed_list_state_valid_ = true;
    observed_available_        = available;
    observed_enabled_          = enabled;
    observed_model_generation_ = model_generation;
}

std::string BluetoothViewModel::derived_status() const
{
    if (!model_.bluetooth_available()) return "Bluetooth Is Unavailable";
    if (model_.bluetooth_radio().hardware_blocked) return "Bluetooth Is Hardware Blocked";
    return model_.bluetooth_on() ? "On" : "Off";
}

}  // namespace lilygo::settings
