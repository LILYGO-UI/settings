#include "components/ui_helpers.hpp"

#include <cm0/typography.h>

#include <cstring>

namespace lilygo::settings::components {

lv_obj_t *find(lv_obj_t *root, const char *name) noexcept
{
    return root ? lv_obj_find_by_name(root, name) : nullptr;
}

void set_text(lv_obj_t *label, const char *text) noexcept
{
    if (!label) return;
    const char *next = text && text[0] ? text : "--";
    const char *current = lv_label_get_text(label);
    if (current && std::strcmp(current, next) == 0) return;
    lv_label_set_text(label, next);
}

void set_switch(lv_obj_t *control, bool checked, bool enabled) noexcept
{
    if (!control) return;
    if (checked)
        lv_obj_add_state(control, LV_STATE_CHECKED);
    else
        lv_obj_remove_state(control, LV_STATE_CHECKED);
    if (enabled)
        lv_obj_remove_state(control, LV_STATE_DISABLED);
    else
        lv_obj_add_state(control, LV_STATE_DISABLED);
}

}  // namespace lilygo::settings::components
