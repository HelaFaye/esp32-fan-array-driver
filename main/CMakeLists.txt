idf_component_register(
    SRCS "app_main.c"
    INCLUDE_DIRS "."
    REQUIRES fan_timing fan_controller fan_ledc fan_tach esp_timer
)
