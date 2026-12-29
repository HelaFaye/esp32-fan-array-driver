#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "fan_controller.h"
#include "fan_ledc.h"
#include "fan_tach.h"
#include "fan_timing.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "fan_hub_v1";

/* ESP-IDF omits disabled bool options from sdkconfig.h, so a disabled option
   cannot be used as a value. Map it to an explicit value here. */
#if CONFIG_FAN_LEDC_OUTPUT_INVERT
#define FAN_HUB_LEDC_OUTPUT_INVERT true
#else
#define FAN_HUB_LEDC_OUTPUT_INVERT false
#endif

#if CONFIG_FAN_CONTROLLER_ENABLE
static fan_controller_t s_fans[FAN_HUB_MAX_CHANNELS];

static const uint32_t target_rpm[FAN_HUB_MAX_CHANNELS] = {
    CONFIG_FAN_CONTROLLER_TARGET_RPM_0,
    CONFIG_FAN_CONTROLLER_TARGET_RPM_1,
    CONFIG_FAN_CONTROLLER_TARGET_RPM_2,
    CONFIG_FAN_CONTROLLER_TARGET_RPM_3
};
static const uint16_t target_phase[FAN_HUB_MAX_CHANNELS] = {
    CONFIG_FAN_CONTROLLER_TARGET_PHASE_DEG_X10_0,
    CONFIG_FAN_CONTROLLER_TARGET_PHASE_DEG_X10_1,
    CONFIG_FAN_CONTROLLER_TARGET_PHASE_DEG_X10_2,
    CONFIG_FAN_CONTROLLER_TARGET_PHASE_DEG_X10_3
};
static const uint32_t startup_delay_ms[FAN_HUB_MAX_CHANNELS] = {
    CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_0,
    CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_1,
    CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_2,
    CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_3
};
static const int pwm_gpio[FAN_HUB_MAX_CHANNELS] = {
    CONFIG_FAN_LEDC_GPIO_0, CONFIG_FAN_LEDC_GPIO_1,
    CONFIG_FAN_LEDC_GPIO_2, CONFIG_FAN_LEDC_GPIO_3
};
static const int tach_gpio[FAN_HUB_MAX_CHANNELS] = {
    CONFIG_FAN_TACH_GPIO_0, CONFIG_FAN_TACH_GPIO_1,
    CONFIG_FAN_TACH_GPIO_2, CONFIG_FAN_TACH_GPIO_3
};

static bool reserved_supermini_gpio(int gpio)
{
    switch (gpio) {
    case 0: case 3: case 19: case 20:
    case 33: case 34: case 35: case 36: case 37:
    case 39: case 40: case 41: case 42:
    case 43: case 44: case 45: case 46: case 48:
        return true;
    default:
        return false;
    }
}

static int validate_board_gpio_profile(void)
{
    int pins[FAN_HUB_MAX_CHANNELS * 2u];
    for (uint8_t i = 0; i < FAN_HUB_MAX_CHANNELS; ++i) {
        pins[i] = pwm_gpio[i];
        pins[i + FAN_HUB_MAX_CHANNELS] = tach_gpio[i];
    }
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); ++i) {
        if (pins[i] < 0 || pins[i] > 48 || reserved_supermini_gpio(pins[i])) {
            ESP_LOGE(TAG, "GPIO%d is reserved/invalid for the current SuperMini profile", pins[i]);
            return -1;
        }
        for (size_t j = 0; j < i; ++j) {
            if (pins[i] == pins[j]) {
                ESP_LOGE(TAG, "GPIO%d is assigned to multiple fan signals", pins[i]);
                return -1;
            }
        }
    }
    return 0;
}

static int init_controllers(uint64_t now_us)
{
    for (uint8_t i = 0; i < FAN_HUB_MAX_CHANNELS; ++i) {
        const fan_controller_config_t config = {
            .target_rpm = target_rpm[i],
            .maximum_rpm = CONFIG_FAN_CONTROLLER_MAXIMUM_RPM,
            .minimum_stable_rpm = CONFIG_FAN_CONTROLLER_MINIMUM_STABLE_RPM,
            .tach_pulses_per_revolution = CONFIG_FAN_CONTROLLER_TACH_PULSES_PER_REVOLUTION,
            .startup_duty_bp = CONFIG_FAN_CONTROLLER_STARTUP_DUTY_BP,
            .minimum_running_duty_bp = CONFIG_FAN_CONTROLLER_MINIMUM_RUNNING_DUTY_BP,
            .feed_forward_duty_bp = CONFIG_FAN_CONTROLLER_FEED_FORWARD_DUTY_BP,
            .fail_safe_duty_bp = CONFIG_FAN_CONTROLLER_FAIL_SAFE_DUTY_BP,
            .kp_duty_bp_per_full_scale_error = CONFIG_FAN_CONTROLLER_KP,
            .ki_duty_bp_per_full_scale_error_s = CONFIG_FAN_CONTROLLER_KI,
            .integral_limit_bp = CONFIG_FAN_CONTROLLER_INTEGRAL_LIMIT_BP,
            .blade_count = CONFIG_FAN_CONTROLLER_BLADE_COUNT,
            .target_phase_deg_x10 = target_phase[i],
            .phase_speed_gate_rpm = CONFIG_FAN_CONTROLLER_PHASE_SPEED_GATE_RPM,
            .phase_kp_q16_rpm_per_us = CONFIG_FAN_CONTROLLER_PHASE_KP_Q16,
            .startup_delay_us = (uint64_t)startup_delay_ms[i] * 1000u,
            .startup_hold_us = (uint64_t)CONFIG_FAN_CONTROLLER_STARTUP_HOLD_MS * 1000u,
            .startup_timeout_us = (uint64_t)CONFIG_FAN_CONTROLLER_STARTUP_TIMEOUT_MS * 1000u,
            .tach_timeout_us = (uint64_t)CONFIG_FAN_CONTROLLER_TACH_TIMEOUT_MS * 1000u,
            .watchdog_timeout_us = (uint64_t)CONFIG_FAN_CONTROLLER_WATCHDOG_TIMEOUT_MS * 1000u,
            .recovery_hold_us = (uint64_t)CONFIG_FAN_CONTROLLER_RECOVERY_HOLD_MS * 1000u,
            .update_interval_us = (uint64_t)CONFIG_FAN_CONTROLLER_UPDATE_INTERVAL_MS * 1000u,
            .maximum_duty_slew_bp_per_s = CONFIG_FAN_CONTROLLER_MAX_DUTY_SLEW_BP_PER_S,
            .watchdog_recovery_hold_us =
                (uint64_t)CONFIG_FAN_CONTROLLER_WATCHDOG_RECOVERY_HOLD_MS * 1000u,
            .watchdog_max_auto_recoveries = CONFIG_FAN_CONTROLLER_WATCHDOG_MAX_AUTO_RECOVERIES
        };
        if (fan_controller_init(&s_fans[i], &config, now_us) != 0) {
            ESP_LOGE(TAG, "invalid characterized controller profile on fan %u", (unsigned)i);
            return -1;
        }
    }
    return 0;
}

/* Telemetry handed from the Core 1 control loop to Core 0, which does all the
   periodic logging. Core 1 only copies a snapshot here once per second inside
   a short critical section: no console output, driver calls or blocking. */
typedef struct {
    uint32_t sequence; /* 0 until the first publish */
    fan_controller_output_t output[FAN_HUB_MAX_CHANNELS];
    uint16_t ledc_duty[FAN_HUB_MAX_CHANNELS];
    uint32_t controller_time_errors;
    uint32_t ledc_update_failures;
    uint32_t ledc_fallback_failures;
    esp_err_t last_ledc_error;
} fan_hub_telemetry_t;

static fan_hub_telemetry_t s_telemetry;
static portMUX_TYPE s_telemetry_mux = portMUX_INITIALIZER_UNLOCKED;

static uint16_t duty_bp_to_ledc(uint16_t duty_bp)
{
    return (uint16_t)(((uint32_t)duty_bp * FAN_LEDC_DUTY_MAX + 5000u) / 10000u);
}

static void controller_core1_task(void *argument)
{
    (void)argument;
    ESP_LOGI(TAG, "real-time controller running on CPU %d", xPortGetCoreID());

    if (validate_board_gpio_profile() != 0 ||
        init_controllers((uint64_t)esp_timer_get_time()) != 0) {
        ESP_LOGE(TAG, "board/controller profile rejected; PWM remains off");
        vTaskDelete(NULL);
        return;
    }

    const fan_ledc_config_t ledc = {
        .channel_count = FAN_HUB_MAX_CHANNELS,
        .gpio_num = {
            CONFIG_FAN_LEDC_GPIO_0, CONFIG_FAN_LEDC_GPIO_1,
            CONFIG_FAN_LEDC_GPIO_2, CONFIG_FAN_LEDC_GPIO_3
        },
        .output_invert = FAN_HUB_LEDC_OUTPUT_INVERT
    };
    esp_err_t error = fan_ledc_init(&ledc);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "LEDC initialization failed: %s", esp_err_to_name(error));
        vTaskDelete(NULL);
        return;
    }

    const fan_tach_config_t tach = {
        .channel_count = FAN_HUB_MAX_CHANNELS,
        .gpio_num = {
            CONFIG_FAN_TACH_GPIO_0, CONFIG_FAN_TACH_GPIO_1,
            CONFIG_FAN_TACH_GPIO_2, CONFIG_FAN_TACH_GPIO_3
        },
        .queue_depth = CONFIG_FAN_TACH_CAPTURE_QUEUE_DEPTH,
        .glitch_filter_ns = CONFIG_FAN_TACH_GLITCH_FILTER_NS,
        .minimum_edge_interval_us = CONFIG_FAN_TACH_MIN_EDGE_INTERVAL_US
    };
    error = fan_tach_init(&tach);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "PCNT/GPIO tach initialization failed: %s", esp_err_to_name(error));
        vTaskDelete(NULL);
        return;
    }

    uint16_t duties[FAN_HUB_MAX_CHANNELS] = {0};
    error = fan_ledc_apply_duties(duties, FAN_HUB_MAX_CHANNELS);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "could not establish zero-duty outputs: %s", esp_err_to_name(error));
        vTaskDelete(NULL);
        return;
    }

    /* Subscribe to the ESP-IDF Task Watchdog only now: the init-failure paths
       above delete this task, and a deleted subscribed task would itself trip
       the watchdog. With CONFIG_ESP_TASK_WDT_PANIC a hang here resets the
       chip instead of leaving LEDC at its last duty. The controller's own
       update-gap watchdog still covers stalls that end. */
    error = esp_task_wdt_add(NULL);
    const bool task_wdt_subscribed = error == ESP_OK;
    if (!task_wdt_subscribed) {
        ESP_LOGE(TAG, "task watchdog subscription failed (%s); a hang will not reset the chip",
                 esp_err_to_name(error));
    }

    TickType_t last_wake = xTaskGetTickCount();
    TickType_t wait_ticks = pdMS_TO_TICKS(CONFIG_FAN_CONTROLLER_UPDATE_INTERVAL_MS);
    if (wait_ticks == 0) wait_ticks = 1;
    uint64_t last_publish_us = 0u;
    fan_controller_output_t outputs[FAN_HUB_MAX_CHANNELS] = {0};
    uint32_t controller_time_errors = 0u;
    uint32_t ledc_update_failures = 0u;
    uint32_t ledc_fallback_failures = 0u;
    esp_err_t last_ledc_error = ESP_OK;
#if CONFIG_FAN_CONTROLLER_TWDT_SELFTEST_HANG
    const uint64_t selftest_hang_at_us =
        (uint64_t)esp_timer_get_time() + UINT64_C(3000000);
#endif

    for (;;) {
        fan_tach_edge_t edge;

        while (fan_tach_read_edge(&edge)) {
            if (edge.channel < FAN_HUB_MAX_CHANNELS) {
                (void)fan_controller_observe_tach_edge(
                    &s_fans[edge.channel], edge.edge_index, edge.timestamp_us);
            }
        }
        /* Sample time after draining so drained edge timestamps are not newer
           than the controller step time (the controller also saturates). */
        const uint64_t now_us = (uint64_t)esp_timer_get_time();

        for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
            if (fan_controller_step(&s_fans[channel], now_us, &outputs[channel]) != 0) {
                ++controller_time_errors;
                duties[channel] = duty_bp_to_ledc(CONFIG_FAN_CONTROLLER_FAIL_SAFE_DUTY_BP);
                continue;
            }
            duties[channel] = duty_bp_to_ledc(outputs[channel].commanded_duty_bp);
        }

        error = fan_ledc_apply_duties(duties, FAN_HUB_MAX_CHANNELS);
        if (error != ESP_OK) {
            ++ledc_update_failures;
            last_ledc_error = error;
            for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
                duties[channel] = duty_bp_to_ledc(CONFIG_FAN_CONTROLLER_FAIL_SAFE_DUTY_BP);
            }
            error = fan_ledc_apply_duties(duties, FAN_HUB_MAX_CHANNELS);
            if (error != ESP_OK) {
                ++ledc_fallback_failures;
                last_ledc_error = error;
            }
        }

        /* Hand the latest state to Core 0 for logging; never log from here. */
        if (now_us - last_publish_us >= UINT64_C(1000000)) {
            portENTER_CRITICAL(&s_telemetry_mux);
            ++s_telemetry.sequence;
            memcpy(s_telemetry.output, outputs, sizeof(outputs));
            memcpy(s_telemetry.ledc_duty, duties, sizeof(duties));
            s_telemetry.controller_time_errors = controller_time_errors;
            s_telemetry.ledc_update_failures = ledc_update_failures;
            s_telemetry.ledc_fallback_failures = ledc_fallback_failures;
            s_telemetry.last_ledc_error = last_ledc_error;
            portEXIT_CRITICAL(&s_telemetry_mux);
            last_publish_us = now_us;
        }
#if CONFIG_FAN_CONTROLLER_TWDT_SELFTEST_HANG
        if (now_us >= selftest_hang_at_us) {
            ESP_LOGW(TAG, "FAN_CONTROL_TWDT_SELFTEST hanging control task");
            for (;;) {
                vTaskDelay(portMAX_DELAY);
            }
        }
#endif
        if (task_wdt_subscribed) {
            (void)esp_task_wdt_reset();
        }
        vTaskDelayUntil(&last_wake, wait_ticks);
    }
}

/* Core 0: log each new Core 1 telemetry snapshot. Returns quickly when there
   is none, including when the controller task never started. */
static void log_controller_telemetry(void)
{
    static uint32_t last_sequence;
    static fan_hub_telemetry_t previous;
    fan_hub_telemetry_t snapshot;

    portENTER_CRITICAL(&s_telemetry_mux);
    snapshot = s_telemetry;
    portEXIT_CRITICAL(&s_telemetry_mux);
    if (snapshot.sequence == 0u || snapshot.sequence == last_sequence) {
        return;
    }
    last_sequence = snapshot.sequence;

    for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
        const fan_controller_output_t *output = &snapshot.output[channel];
        ESP_LOGI(TAG,
            "FAN_CONTROL ch=%u status=%u target=%" PRIu32
            " rpm=%" PRIu32 " tach_valid=%u phase_us=%" PRId32
            " phase_valid=%u duty_bp=%u ledc=%u",
            (unsigned)channel, (unsigned)output->status,
            output->target_rpm, output->measured_rpm,
            output->measured_rpm_valid ? 1u : 0u,
            output->phase_error_us, output->phase_error_valid ? 1u : 0u,
            (unsigned)output->commanded_duty_bp,
            (unsigned)snapshot.ledc_duty[channel]);
    }

    /* A published snapshot means fan_tach_init() completed on Core 1. */
    int32_t pulse_counts[FAN_HUB_MAX_CHANNELS] = {0};
    if (fan_tach_read_counts(pulse_counts) == ESP_OK) {
        ESP_LOGI(TAG, "PCNT_1S falling_edges=[%" PRId32 ",%" PRId32 ",%" PRId32 ",%" PRId32 "]",
                 pulse_counts[0], pulse_counts[1], pulse_counts[2], pulse_counts[3]);
    }

    if (snapshot.controller_time_errors != previous.controller_time_errors) {
        ESP_LOGE(TAG, "controller time errors: +%" PRIu32 " (total %" PRIu32 "); fallback duty applied",
                 snapshot.controller_time_errors - previous.controller_time_errors,
                 snapshot.controller_time_errors);
    }
    if (snapshot.ledc_update_failures != previous.ledc_update_failures ||
        snapshot.ledc_fallback_failures != previous.ledc_fallback_failures) {
        ESP_LOGE(TAG, "LEDC duty update failures: total %" PRIu32 ", fallback failures: total %" PRIu32
                 " (last %s)",
                 snapshot.ledc_update_failures, snapshot.ledc_fallback_failures,
                 esp_err_to_name(snapshot.last_ledc_error));
    }
    previous = snapshot;
}
#endif

void app_main(void)
{
    ESP_LOGI(TAG, "FAN_HUB_BOOT target=esp32s3-supermini channels=%u pwm_hz=%u",
             FAN_HUB_MAX_CHANNELS, FAN_LEDC_PWM_FREQUENCY_HZ);

    for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
        uint16_t phase_q16 = 0u;
        if (fan_phase_stagger(FAN_HUB_MAX_CHANNELS, channel, 0u, &phase_q16) != 0) {
            ESP_LOGE(TAG, "phase-plan initialization failed");
            return;
        }
        ESP_LOGI(TAG, "FAN_PHASE_PLAN channel=%u phase_q16=0x%04x",
                 (unsigned)channel, (unsigned)phase_q16);
    }

#if CONFIG_FAN_CONTROLLER_ENABLE
    if (xTaskCreatePinnedToCore(
            controller_core1_task,
            "fan_rt_ctrl",
            6144,
            NULL,
            configMAX_PRIORITIES - 5,
            NULL,
            1) != pdPASS) {
        ESP_LOGE(TAG, "failed to create Core 1 fan controller task");
        return;
    }
    ESP_LOGW(TAG, "FAN_HUB_READY channels=4 outputs=controller-gated core1=real-time core0=protocol");
#else
    ESP_LOGW(TAG, "FAN_HUB_READY channels=4 outputs=disabled reason=hardware-profile-pending");
#endif

    /* app_main stays on Core 0; Wi-Fi/ESP-NOW and host protocol work belongs here.
       It also does all periodic logging for the Core 1 controller. The
       heartbeat shows Core 0 is alive and gives the QEMU smoke test an
       emulated-time marker past the task-watchdog timeout. */
    uint64_t next_heartbeat_us = (uint64_t)esp_timer_get_time() + UINT64_C(5000000);
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
#if CONFIG_FAN_CONTROLLER_ENABLE
        log_controller_telemetry();
#endif
        const uint64_t now_us = (uint64_t)esp_timer_get_time();
        if (now_us >= next_heartbeat_us) {
            ESP_LOGI(TAG, "FAN_HUB_HEARTBEAT uptime_ms=%" PRIu64, now_us / UINT64_C(1000));
            next_heartbeat_us += UINT64_C(5000000);
        }
    }
}
