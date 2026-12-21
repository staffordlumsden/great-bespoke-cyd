#include "console_bridge.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include <cstdio>
#include <cstring>

namespace cpz {
namespace {
const esp_partition_t *console_partition() {
    const auto *console = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    if (!console || console == esp_ota_get_running_partition() ||
        console->address != 0x10000 || console->size != 0x80000) {
        return nullptr;
    }
    esp_app_desc_t description{};
    if (esp_ota_get_partition_description(console, &description) != ESP_OK ||
        std::strncmp(description.project_name, "cyd_launcher", 32) != 0) {
        return nullptr;
    }
    return console;
}
} // namespace

bool console_available() { return console_partition() != nullptr; }

void confirm_first_boot(bool hardware_ok) {
    if (!hardware_ok || !console_available()) {
        return;
    }
    esp_ota_img_states_t state{};
    const auto *running = esp_ota_get_running_partition();
    if (esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
    }
}

bool return_to_console() {
    const auto *console = console_partition();
    if (!console) {
        return false;
    }
    if (esp_ota_set_boot_partition(console) != ESP_OK) {
        return false;
    }
    esp_restart();
    return true;
}
} // namespace cpz
