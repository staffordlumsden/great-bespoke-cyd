idf_component_register(
    SRCS
        "app_main.cpp"
        "console_bridge.cpp"
        "cpz_protocol.cpp"
        "serial_bridge.cpp"
        "ui.cpp"
    INCLUDE_DIRS "." "../../../launcher/firmware/main"
    REQUIRES cyd_hal cyd_clock nvs_flash app_update esp_app_format driver esp_timer
)

# Keep protocol/UI buffers off embedded task stacks and retain compiler evidence.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wframe-larger-than=2048 -Werror=frame-larger-than=2048 -fstack-usage)
