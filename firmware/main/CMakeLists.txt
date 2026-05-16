set(SRCS
    "app_main.c"
    "hal_esp.c"
    "../../src/gfx.c"
    "../../src/pi_controller.c"
    "../../src/profile_runner.c"
    "../../src/safety_monitor.c"
    "../../src/sensor_manager.c"
    "../../src/ui/idle_screen.c"
    "../../src/ui/run_screen.c"
    "../../src/ui/config_menu.c"
    "../../src/ui/fault_screen.c"
)

if(CONFIG_HOTPLATE_STUB_SENSORS)
    list(APPEND SRCS "../../src/sim/thermal_model.c")
endif()

idf_component_register(
    SRCS        ${SRCS}
    INCLUDE_DIRS "." "../../src"
    REQUIRES    driver esp_timer freertos log
    PRIV_REQUIRES esp_driver_gpio esp_driver_ledc esp_driver_spi esp_driver_uart
)
