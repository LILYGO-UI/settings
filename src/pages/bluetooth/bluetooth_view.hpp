#ifndef LILYGO_UI_SETTINGS_PAGES_BLUETOOTH_BLUETOOTH_VIEW_HPP
#define LILYGO_UI_SETTINGS_PAGES_BLUETOOTH_BLUETOOTH_VIEW_HPP

#include "pages/bluetooth/bluetooth_view_model.hpp"

#include <lvgl.h>

#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace lilygo::settings {

class BluetoothView {
public:
    explicit BluetoothView(BluetoothViewModel &view_model) noexcept;
    [[nodiscard]] lv_obj_t *create(lv_obj_t *parent);
    void destroy() noexcept;

private:
    static void presentation_changed(lv_observer_t *observer, lv_subject_t *subject);
    static void switch_changed(lv_event_t *event);
    static void device_clicked(lv_event_t *event);
    static void info_clicked(lv_event_t *event);
    static void action_clicked(lv_event_t *event);
    void create_device_sheet();
    void render_device_sheet();
    void render() noexcept;
    void rebuild_devices();
    void create_empty_row(lv_obj_t *group, const char *message);
    void update_group(lv_obj_t *group, bool paired, bool force_rebuild, std::vector<std::string> &rendered_addresses);

    BluetoothViewModel &view_model_;
    lv_obj_t *root_                  = nullptr;
    lv_obj_t *switch_                = nullptr;
    lv_obj_t *status_                = nullptr;
    lv_obj_t *other_devices_header_  = nullptr;
    lv_obj_t *device_group_          = nullptr;
    lv_obj_t *other_device_group_    = nullptr;
    lv_obj_t *overlay_               = nullptr;
    lv_obj_t *device_name_           = nullptr;
    lv_obj_t *device_address_        = nullptr;
    lv_obj_t *device_status_         = nullptr;
    lv_obj_t *connection_            = nullptr;
    lv_obj_t *forget_                = nullptr;
    lv_obj_t *confirm_               = nullptr;
    lv_obj_t *close_                 = nullptr;
    std::size_t rendered_generation_ = std::numeric_limits<std::size_t>::max();
    bool rendered_available_         = false;
    bool rendered_enabled_           = false;
    bool updating_                   = false;
    std::vector<std::string> rendered_paired_addresses_;
    std::vector<std::string> rendered_other_addresses_;
};

}  // namespace lilygo::settings

#endif
