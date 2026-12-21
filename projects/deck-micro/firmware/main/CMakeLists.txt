idf_component_register(
    SRCS
        "app_main.cpp"
        "console_bridge.cpp"
        "deck_protocol.c"
        "deck_profiles.c"
        "deck_ui.cpp"
        "deck_transport_uart.c"
    INCLUDE_DIRS
        "."
        "../../../launcher/firmware/main"
    REQUIRES
        cyd_hal
        cyd_clock
        nvs_flash
        app_update
        esp_app_format
        driver
        json
        esp_timer
)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wframe-larger-than=2048 -Werror=frame-larger-than=2048 -fstack-usage)
