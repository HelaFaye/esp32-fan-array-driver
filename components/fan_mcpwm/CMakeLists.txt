idf_component_register(
    SRCS "fan_mcpwm.c"
    INCLUDE_DIRS "include"
    REQUIRES fan_timing esp_driver_mcpwm driver esp_rom
)
