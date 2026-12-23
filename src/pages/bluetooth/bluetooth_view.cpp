#include "pages/bluetooth/bluetooth_view.hpp"

#include "components/ui_helpers.hpp"
#include "components/settings_widgets.hpp"

#include <cm0/input.h>
#include <cm0/typography.h>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace lilygo::settings {
namespace {

void layout_device_row(lv_event_t *event)
{
    auto *row      = lv_event_get_target_obj(event);
    auto *info     = components::find(row, "settings_bluetooth_info");
    auto *trailing = components::find(row, "dynamic_row_trailing");
    // Stack the status below the address if it would crowd out the device name.
    const bool narrow                   = lv_obj_get_width(row) < 368;
    static const std::int32_t columns[] = {24, LV_GRID_FR(1), LV_GRID_CONTENT, LV_GRID_CONTENT, LV_GRID_TEMPLATE_LAST};
    static const std::int32_t compact_columns[] = {18, LV_GRID_FR(1), 0, LV_GRID_CONTENT, LV_GRID_TEMPLATE_LAST};
    static const std::int32_t rows[]            = {LV_GRID_FR(1), LV_GRID_FR(1), 1, LV_GRID_TEMPLATE_LAST};
    static const std::int32_t compact_rows[] = {LV_GRID_FR(3), LV_GRID_FR(2), LV_GRID_FR(2), 1, LV_GRID_TEMPLATE_LAST};
    lv_obj_set_grid_dsc_array(row, narrow ? compact_columns : columns, narrow ? compact_rows : rows);
    lv_obj_set_style_pad_left(row, narrow ? 6 : 16, 0);
    lv_obj_set_style_pad_right(row, narrow ? 4 : 12, 0);
    lv_obj_set_style_pad_column(row, narrow ? 2 : 8, 0);
    lv_obj_set_style_max_width(trailing, LV_PCT(100), 0);
    lv_obj_set_grid_cell(trailing, narrow ? LV_GRID_ALIGN_START : LV_GRID_ALIGN_END, narrow ? 1 : 2, 1,
                         narrow ? LV_GRID_ALIGN_START : LV_GRID_ALIGN_CENTER, narrow ? 2 : 0, narrow ? 1 : 2);
    lv_obj_set_grid_cell(info, LV_GRID_ALIGN_CENTER, 3, 1, LV_GRID_ALIGN_CENTER, 0, narrow ? 3 : 2);
    lv_obj_set_grid_cell(components::find(row, "dynamic_row_status"), LV_GRID_ALIGN_CENTER, 0, 1, LV_GRID_ALIGN_CENTER,
                         0, narrow ? 3 : 2);
    lv_obj_set_grid_cell(components::find(row, "dynamic_row_divider"), LV_GRID_ALIGN_STRETCH, 1, 3,
                         LV_GRID_ALIGN_STRETCH, narrow ? 3 : 2, 1);
}

}  // namespace

BluetoothView::BluetoothView(BluetoothViewModel &view_model) noexcept : view_model_(view_model)
{
}

lv_obj_t *BluetoothView::create(lv_obj_t *parent)
{
    destroy();
    root_ = components::create_page(parent, "settings_bluetooth");
    if (!root_) return nullptr;
    lv_obj_set_style_pad_left(root_, 16, 0);
    lv_obj_set_style_pad_right(root_, 16, 0);
    lv_obj_set_style_pad_bottom(root_, 48, 0);
    lv_obj_set_style_pad_row(root_, 10, 0);

    auto constrain = [](lv_obj_t *object) {
        lv_obj_set_width(object, LV_PCT(100));
        lv_obj_set_style_max_width(object, 680, 0);
    };

    auto header = components::create_detail_header(root_, "Bluetooth", "settings_bluetooth_back");
    constrain(header.root);
    auto toggle = components::create_toggle_row(root_, "Bluetooth", nullptr, "settings_bluetooth_switch", true);
    constrain(toggle.root);
    switch_ = toggle.control;
    constrain(components::create_section_label(root_, "MY DEVICES"));
    device_group_ = components::create_group(root_, "settings_bluetooth_device_group");
    constrain(device_group_);

    other_devices_header_ = lv_obj_create(root_);
    lv_obj_set_name_static(other_devices_header_, "settings_bluetooth_other_devices_header");
    lv_obj_remove_style_all(other_devices_header_);
    lv_obj_set_width(other_devices_header_, LV_PCT(100));
    lv_obj_set_height(other_devices_header_, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(other_devices_header_, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(other_devices_header_, 8, 0);
    lv_obj_set_flex_align(other_devices_header_, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(other_devices_header_, LV_OBJ_FLAG_SCROLLABLE);

    auto *other_devices_title = components::create_section_label(other_devices_header_, "OTHER DEVICES");
    lv_obj_set_width(other_devices_title, LV_SIZE_CONTENT);
    status_ = components::create_label(other_devices_header_, "", 16, components::theme::section_label,
                                       "settings_bluetooth_status");
    lv_obj_set_width(status_, 0);
    lv_obj_set_flex_grow(status_, 1);
    lv_obj_set_style_text_align(status_, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_add_event_cb(
        other_devices_header_,
        [](lv_event_t *event) {
            auto *header       = lv_event_get_target_obj(event);
            auto *status       = static_cast<lv_obj_t *>(lv_event_get_user_data(event));
            const bool stacked = lv_obj_get_content_width(header) < 360;
            const auto flow    = stacked ? LV_FLEX_FLOW_COLUMN : LV_FLEX_FLOW_ROW;
            if (lv_obj_get_style_flex_flow(header, LV_PART_MAIN) == flow) return;
            lv_obj_set_flex_flow(header, flow);
            lv_obj_set_flex_align(header, LV_FLEX_ALIGN_START, stacked ? LV_FLEX_ALIGN_START : LV_FLEX_ALIGN_CENTER,
                                  LV_FLEX_ALIGN_CENTER);
            lv_obj_set_flex_grow(status, stacked ? 0 : 1);
            lv_obj_set_width(status, stacked ? LV_PCT(100) : 0);
            lv_obj_set_style_text_align(status, stacked ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT, 0);
        },
        LV_EVENT_SIZE_CHANGED, status_);
    constrain(other_devices_header_);
    other_device_group_ = components::create_group(root_, "settings_bluetooth_other_devices_group");
    constrain(other_device_group_);
    create_device_sheet();

    lv_obj_add_event_cb(switch_, switch_changed, LV_EVENT_VALUE_CHANGED, this);
    lv_subject_add_observer_obj(view_model_.revision_subject(), presentation_changed, root_, this);
    render();
    return root_;
}

void BluetoothView::destroy() noexcept
{
    if (root_ && lv_obj_is_valid(root_)) lv_obj_delete(root_);
    root_ = switch_ = status_ = other_devices_header_ = device_group_ = other_device_group_ = nullptr;
    overlay_ = device_name_ = device_address_ = device_status_ = connection_ = forget_ = confirm_ = close_ = nullptr;
    rendered_generation_                      = std::numeric_limits<std::size_t>::max();
    rendered_available_                       = false;
    rendered_enabled_                         = false;
    updating_                                 = false;
    rendered_paired_addresses_.clear();
    rendered_other_addresses_.clear();
}

void BluetoothView::presentation_changed(lv_observer_t *observer, lv_subject_t *)
{
    static_cast<BluetoothView *>(lv_observer_get_user_data(observer))->render();
}

void BluetoothView::switch_changed(lv_event_t *event)
{
    auto *self = static_cast<BluetoothView *>(lv_event_get_user_data(event));
    if (self->updating_) return;
    self->view_model_.set_enabled(lv_obj_has_state(lv_event_get_target_obj(event), LV_STATE_CHECKED));
}

void BluetoothView::device_clicked(lv_event_t *event)
{
    auto *self         = static_cast<BluetoothView *>(lv_event_get_user_data(event));
    const auto encoded = reinterpret_cast<std::uintptr_t>(lv_obj_get_user_data(lv_event_get_target_obj(event)));
    if (encoded != 0) self->view_model_.connect(encoded - 1U);
}

void BluetoothView::info_clicked(lv_event_t *event)
{
    auto *self         = static_cast<BluetoothView *>(lv_event_get_user_data(event));
    auto *row          = lv_obj_get_parent(lv_event_get_target_obj(event));
    const auto encoded = reinterpret_cast<std::uintptr_t>(lv_obj_get_user_data(row));
    if (encoded != 0) self->view_model_.open_device(encoded - 1U);
}

void BluetoothView::action_clicked(lv_event_t *event)
{
    auto *self   = static_cast<BluetoothView *>(lv_event_get_user_data(event));
    auto *button = lv_event_get_target_obj(event);
    if (button == self->connection_)
        self->view_model_.toggle_connection();
    else if (button == self->forget_)
        self->view_model_.request_forget();
    else if (button == self->confirm_)
        self->view_model_.confirm_forget();
    else
        self->view_model_.close_device();
}

void BluetoothView::create_device_sheet()
{
    using namespace components;
    overlay_ = lv_obj_create(root_);
    lv_obj_remove_style_all(overlay_);
    lv_obj_set_name_static(overlay_, "settings_bluetooth_manage_overlay");
    cm0_input_set_focus_scope(overlay_);
    lv_obj_add_flag(overlay_, LV_OBJ_FLAG_FLOATING);
    lv_obj_add_flag(overlay_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(overlay_, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(overlay_, lv_color_hex(theme::modal_scrim.rgb), 0);
    lv_obj_set_style_bg_opa(overlay_, theme::modal_scrim.opacity, 0);
    lv_obj_add_event_cb(
        root_,
        [](lv_event_t *event) {
            auto *page    = lv_event_get_target_obj(event);
            auto *overlay = static_cast<lv_obj_t *>(lv_event_get_user_data(event));
            lv_obj_set_size(overlay, lv_obj_get_width(page), lv_obj_get_height(page));
            lv_obj_align(overlay, LV_ALIGN_TOP_LEFT, -lv_obj_get_style_pad_left(page, LV_PART_MAIN),
                         -lv_obj_get_style_pad_top(page, LV_PART_MAIN));
        },
        LV_EVENT_SIZE_CHANGED, overlay_);

    auto *sheet = create_surface(overlay_, "settings_bluetooth_manage_sheet");
    lv_obj_set_width(sheet, LV_PCT(90));
    lv_obj_set_style_max_width(sheet, 400, 0);
    lv_obj_set_style_max_height(sheet, LV_PCT(94), 0);
    lv_obj_set_style_pad_row(sheet, 4, 0);
    lv_obj_set_style_pad_bottom(sheet, 6, 0);
    lv_obj_set_style_radius(sheet, 16, 0);
    lv_obj_add_flag(sheet, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(sheet, LV_DIR_VER);
    lv_obj_center(sheet);

    device_name_    = create_label(sheet, "", 22, theme::container_title, "settings_bluetooth_device_name");
    device_address_ = create_label(sheet, "", 14, theme::section_label, "settings_bluetooth_device_address");
    device_status_  = create_label(sheet, "", 16, theme::section_label, "settings_bluetooth_device_status");
    for (auto *label : {device_name_, device_address_, device_status_})
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_margin_bottom(device_status_, 8, 0);
    connection_ = create_text_button(sheet, "settings_bluetooth_connection", "Disconnect");
    forget_ = create_text_button(sheet, "settings_bluetooth_forget", "Forget This Device", theme::destructive_action);
    close_  = create_text_button(sheet, "settings_bluetooth_manage_cancel", "Done", theme::container_title);
    // Put Cancel first so a double tap on Forget This Device does not confirm removal.
    confirm_ =
        create_text_button(sheet, "settings_bluetooth_forget_confirm", "Forget Device", theme::destructive_action);
    for (auto *button : {connection_, forget_, confirm_, close_}) {
        lv_obj_set_style_border_width(button, 1, 0);
        lv_obj_set_style_border_side(button, LV_BORDER_SIDE_TOP, 0);
        lv_obj_set_style_border_color(button, lv_color_hex(theme::border.rgb), 0);
        lv_obj_set_style_radius(button, 0, 0);
        lv_obj_add_event_cb(button, action_clicked, LV_EVENT_CLICKED, this);
    }
}

void BluetoothView::render_device_sheet()
{
    const auto *device = view_model_.managed_device();
    lv_obj_set_flag(overlay_, LV_OBJ_FLAG_HIDDEN, !device);
    if (!device) return;
    const auto &state = view_model_.presentation();
    components::set_text(device_name_, device->name.empty() ? "Unknown Device" : device->name.c_str());
    components::set_text(device_address_, device->address.c_str());
    components::set_text(device_status_, state.device_status.c_str());
    components::set_text(lv_obj_get_child(connection_, 0), device->connected ? "Disconnect" : "Connect");
    components::set_text(lv_obj_get_child(close_, 0), state.confirming_forget ? "Cancel" : "Done");
    lv_obj_set_flag(connection_, LV_OBJ_FLAG_HIDDEN, state.confirming_forget);
    lv_obj_set_flag(forget_, LV_OBJ_FLAG_HIDDEN, state.confirming_forget || !device->paired);
    lv_obj_set_flag(confirm_, LV_OBJ_FLAG_HIDDEN, !state.confirming_forget);
    for (auto *button : {connection_, forget_, confirm_})
        lv_obj_set_state(button, LV_STATE_DISABLED, !state.control_enabled);
}

void BluetoothView::render() noexcept
{
    const auto &state = view_model_.presentation();
    updating_         = true;
    components::set_switch(switch_, state.enabled, state.control_enabled);
    updating_ = false;
    components::set_text(status_, state.status.c_str());
    render_device_sheet();
    if (rendered_generation_ != state.list_generation || rendered_available_ != state.available ||
        rendered_enabled_ != state.enabled)
        rebuild_devices();
}

void BluetoothView::rebuild_devices()
{
    const auto &state = view_model_.presentation();
    const auto page_scroll_y = root_ ? lv_obj_get_scroll_y(root_) : 0;
    const bool force_rebuild = rendered_available_ != state.available || rendered_enabled_ != state.enabled;
    if (!state.available || !state.enabled) {
        lv_obj_clean(device_group_);
        lv_obj_clean(other_device_group_);
        rendered_paired_addresses_.clear();
        rendered_other_addresses_.clear();
        create_empty_row(device_group_, !state.available ? "Bluetooth Unavailable" : "Bluetooth Is Off");
        create_empty_row(other_device_group_, !state.available ? "Bluetooth Unavailable" : "Bluetooth Is Off");
    } else {
        update_group(device_group_, true, force_rebuild, rendered_paired_addresses_);
        update_group(other_device_group_, false, force_rebuild, rendered_other_addresses_);
    }
    lv_obj_update_layout(root_);
    if (page_scroll_y > 0) lv_obj_scroll_to_y(root_, page_scroll_y, LV_ANIM_OFF);
    rendered_generation_ = state.list_generation;
    rendered_available_  = state.available;
    rendered_enabled_    = state.enabled;
}

void BluetoothView::create_empty_row(lv_obj_t *group, const char *message)
{
    auto *label = components::create_label(group, message, 18, components::theme::section_label);
    lv_obj_set_style_pad_all(label, 16, 0);
    lv_obj_set_height(group, LV_SIZE_CONTENT);
}

void BluetoothView::update_group(lv_obj_t *group, bool paired, bool force_rebuild,
                                 std::vector<std::string> &rendered_addresses)
{
    const auto &devices = view_model_.devices();
    const auto &connecting = view_model_.presentation().connecting_address;
    const auto trailing_text = [&](const BluetoothDevice &device) {
        if (device.address == connecting) return device.paired ? "Reconnecting..." : "Pairing...";
        if (device.connected) return "Connected";
        return device.paired ? "Not Connected" : "";
    };
    std::vector<std::size_t> visible_indices;
    std::vector<std::string> addresses;
    visible_indices.reserve(devices.size());
    addresses.reserve(devices.size());
    for (std::size_t index = 0; index < devices.size(); ++index) {
        const auto &device = devices[index];
        // Anonymous advertisements are not useful in this screen: without a
        // name there is no reliable indication that the device accepts pairing.
        // Keep paired or connected devices visible for management.
        if (device.paired != paired || (!paired && !device.connected && device.name.empty())) continue;
        visible_indices.push_back(index);
        addresses.push_back(device.address);
    }

    std::vector<std::size_t> ordered_indices;
    bool same_rows = !force_rebuild && addresses.size() == rendered_addresses.size();
    if (same_rows && !addresses.empty()) {
        ordered_indices.reserve(rendered_addresses.size());
        for (const auto &rendered_address : rendered_addresses) {
            const auto found = std::find_if(visible_indices.begin(), visible_indices.end(), [&](std::size_t index) {
                return devices[index].address == rendered_address;
            });
            if (found == visible_indices.end()) {
                same_rows = false;
                break;
            }
            ordered_indices.push_back(*found);
        }
    }
    const auto child_count = lv_obj_get_child_count(group);
    if (addresses.empty())
        same_rows = same_rows && child_count == 1 && lv_obj_get_user_data(lv_obj_get_child(group, 0)) == nullptr;
    else
        same_rows = same_rows && child_count == static_cast<std::uint32_t>(addresses.size());

    if (same_rows) {
        if (addresses.empty()) return;
        for (std::size_t row_index = 0; row_index < ordered_indices.size(); ++row_index) {
            const auto device_index = ordered_indices[row_index];
            const auto &device      = devices[device_index];
            auto *row               = lv_obj_get_child(group, static_cast<std::int32_t>(row_index));
            components::set_text(components::find(row, "settings_dynamic_row_title"),
                                 device.name.empty() ? "Unknown Device" : device.name.c_str());
            components::set_text(components::find(row, "settings_dynamic_row_subtitle"), device.address.c_str());
            if (auto *trailing = components::find(row, "dynamic_row_trailing"))
                lv_label_set_text(trailing, trailing_text(device));
            if (auto *status = components::find(row, "dynamic_row_status"))
                lv_obj_set_flag(status, LV_OBJ_FLAG_HIDDEN, !device.connected || device.address == connecting);
            lv_obj_set_flag(components::find(row, "settings_bluetooth_info"), LV_OBJ_FLAG_HIDDEN,
                            !device.paired && !device.connected);
            lv_obj_set_user_data(row, reinterpret_cast<void *>(static_cast<std::uintptr_t>(device_index + 1U)));
        }
        return;
    }

    rendered_addresses = std::move(addresses);
    lv_obj_clean(group);
    if (visible_indices.empty()) {
        create_empty_row(group, paired ? "No Paired Devices" : "No Devices Found");
    } else {
        for (const auto device_index : visible_indices) {
            const auto &device = devices[device_index];
            const char *title  = device.name.empty() ? "Unknown Device" : device.name.c_str();
            lv_obj_t *row = components::create_dynamic_row(group, title, device.address.c_str(), trailing_text(device),
                                                            device.connected && device.address != connecting, false, true);
            lv_obj_set_user_data(row, reinterpret_cast<void *>(static_cast<std::uintptr_t>(device_index + 1U)));
            lv_obj_add_event_cb(row, device_clicked, LV_EVENT_CLICKED, this);
            auto *info = components::create_info_button(row, "settings_bluetooth_info");
            lv_obj_set_flag(info, LV_OBJ_FLAG_HIDDEN, !device.paired && !device.connected);
            lv_obj_add_event_cb(info, info_clicked, LV_EVENT_CLICKED, this);
            lv_obj_add_event_cb(row, layout_device_row, LV_EVENT_SIZE_CHANGED, nullptr);
        }
        lv_obj_set_height(group, 2 + static_cast<std::int32_t>(visible_indices.size() * 82U));
    }
    lv_obj_update_layout(group);
}

}  // namespace lilygo::settings
