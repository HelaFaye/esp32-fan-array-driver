#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <inttypes.h>
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fan_controller.h"
#include "fan_mcpwm.h"
#include "fan_tach.h"
#include "fan_timing.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "fan_hub";
#if CONFIG_FAN_CONTROLLER_ENABLE
typedef struct { bool have; uint32_t previous; uint64_t accumulated; } capture_clock_t;
static fan_controller_t s_controller[FAN_HUB_MAX_CHANNELS];
static capture_clock_t s_clock[FAN_HUB_MAX_CHANNELS];
static uint64_t s_capture_epoch_us;
static uint32_t s_capture_hz;
static const uint32_t s_target[FAN_HUB_MAX_CHANNELS] = {
 CONFIG_FAN_CONTROLLER_TARGET_RPM_0, CONFIG_FAN_CONTROLLER_TARGET_RPM_1,
 CONFIG_FAN_CONTROLLER_TARGET_RPM_2, CONFIG_FAN_CONTROLLER_TARGET_RPM_3
};
static const uint32_t s_delay_ms[FAN_HUB_MAX_CHANNELS] = {
 CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_0, CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_1,
 CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_2, CONFIG_FAN_CONTROLLER_STARTUP_DELAY_MS_3
};
static const int s_pwm_gpio[FAN_HUB_MAX_CHANNELS] = {
 CONFIG_FAN_PWM_GPIO_0, CONFIG_FAN_PWM_GPIO_1, CONFIG_FAN_PWM_GPIO_2, CONFIG_FAN_PWM_GPIO_3
};
static const int s_tach_gpio[FAN_HUB_MAX_CHANNELS] = {
 CONFIG_FAN_TACH_GPIO_0, CONFIG_FAN_TACH_GPIO_1, CONFIG_FAN_TACH_GPIO_2, CONFIG_FAN_TACH_GPIO_3
};

static int validate_controller_profile(void)
{
 if (CONFIG_FAN_PWM_CHANNEL_COUNT != 4 ||
     CONFIG_FAN_PWM_FREQUENCY_HZ <= 0 ||
     CONFIG_FAN_PWM_RESOLUTION_HZ <= 0 ||
     CONFIG_FAN_PWM_RESOLUTION_HZ % CONFIG_FAN_PWM_FREQUENCY_HZ != 0) return -1;
 const uint32_t period = (uint32_t)(CONFIG_FAN_PWM_RESOLUTION_HZ / CONFIG_FAN_PWM_FREQUENCY_HZ);
 if (period < 2u || CONFIG_FAN_PWM_SYNC_GPIO < 0) return -1;
 const uint32_t minimum_duty = (FAN_PWM_MAX_DUTY_BP + period - 1u) / period;
 if (CONFIG_FAN_PWM_BOOT_DUTY_BP < minimum_duty ||
     CONFIG_FAN_PWM_BOOT_DUTY_BP != CONFIG_FAN_CONTROLLER_MINIMUM_RUNNING_DUTY_BP ||
     CONFIG_FAN_CONTROLLER_STARTUP_DUTY_BP < minimum_duty ||
     CONFIG_FAN_CONTROLLER_FEED_FORWARD_DUTY_BP < minimum_duty ||
     CONFIG_FAN_CONTROLLER_FAIL_SAFE_DUTY_BP < minimum_duty) {
  ESP_LOGE(TAG, "PWM duties do not map to valid compare ticks or boot duty differs from running floor");
  return -1;
 }
 const int pins[9] = {
  s_pwm_gpio[0], s_pwm_gpio[1], s_pwm_gpio[2], s_pwm_gpio[3],
  s_tach_gpio[0], s_tach_gpio[1], s_tach_gpio[2], s_tach_gpio[3],
  CONFIG_FAN_PWM_SYNC_GPIO
 };
 for (size_t i = 0; i < 9; ++i) {
  if (pins[i] < 0 || pins[i] > 48) return -1;
  for (size_t j = 0; j < i; ++j) {
   if (pins[i] == pins[j]) {
    ESP_LOGE(TAG, "duplicate PWM/tach/sync GPIO assignment: GPIO%d", pins[i]);
    return -1;
   }
  }
 }
 return 0;
}

static int initialize_controllers(uint64_t now_us)
{
 for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
  const fan_controller_config_t c = {
   .target_rpm = s_target[channel],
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
   .startup_delay_us = (uint64_t)s_delay_ms[channel] * 1000u,
   .startup_hold_us = (uint64_t)CONFIG_FAN_CONTROLLER_STARTUP_HOLD_MS * 1000u,
   .startup_timeout_us = (uint64_t)CONFIG_FAN_CONTROLLER_STARTUP_TIMEOUT_MS * 1000u,
   .tach_timeout_us = (uint64_t)CONFIG_FAN_CONTROLLER_TACH_TIMEOUT_MS * 1000u,
   .watchdog_timeout_us = (uint64_t)CONFIG_FAN_CONTROLLER_WATCHDOG_TIMEOUT_MS * 1000u,
   .recovery_hold_us = (uint64_t)CONFIG_FAN_CONTROLLER_RECOVERY_HOLD_MS * 1000u,
   .update_interval_us = (uint64_t)CONFIG_FAN_CONTROLLER_UPDATE_INTERVAL_MS * 1000u,
   .maximum_duty_slew_bp_per_s = CONFIG_FAN_CONTROLLER_MAX_DUTY_SLEW_BP_PER_S
  };
  if (fan_controller_init(&s_controller[channel], &c, now_us) != 0) {
   ESP_LOGE(TAG, "invalid fan controller profile on channel=%u", (unsigned)channel);
   return -1;
  }
 }
 return 0;
}

static uint64_t capture_ticks_to_us(uint64_t ticks)
{
 return (ticks / s_capture_hz) * UINT64_C(1000000) +
        ((ticks % s_capture_hz) * UINT64_C(1000000)) / s_capture_hz;
}

static void drain_tach_edges(void)
{
 fan_tach_edge_t edge;
 while (fan_tach_read_edge(&edge)) {
  if (edge.channel >= FAN_HUB_MAX_CHANNELS) continue;
  capture_clock_t *clock = &s_clock[edge.channel];
  if (!clock->have) {
   clock->accumulated = edge.capture_ticks;
   clock->have = true;
  } else {
   /* Unsigned subtraction preserves elapsed ticks across the 32-bit timer wrap. */
   clock->accumulated += (uint32_t)(edge.capture_ticks - clock->previous);
  }
  clock->previous = edge.capture_ticks;
  const uint64_t observed_us = s_capture_epoch_us + capture_ticks_to_us(clock->accumulated);
  (void)fan_controller_observe_tach_edge(
      &s_controller[edge.channel], edge.edge_index, observed_us);
 }
}

static void fan_controller_task(void *argument)
{
 (void)argument;
 TickType_t last_wake = xTaskGetTickCount();
 TickType_t wait_ticks = pdMS_TO_TICKS(CONFIG_FAN_CONTROLLER_UPDATE_INTERVAL_MS);
 if (wait_ticks == 0) wait_ticks = 1;
 uint64_t last_log_us = 0u;
 for (;;) {
  const uint64_t now_us = (uint64_t)esp_timer_get_time();
  uint16_t duties[FAN_HUB_MAX_CHANNELS] = {0};
  fan_controller_output_t output;
  drain_tach_edges();

  for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
   if (fan_controller_step(&s_controller[channel], now_us, &output) != 0) {
    ESP_LOGE(TAG, "controller update error channel=%u", (unsigned)channel);
    duties[channel] = CONFIG_FAN_CONTROLLER_FAIL_SAFE_DUTY_BP;
    continue;
   }
   duties[channel] = output.commanded_duty_bp;
   if (now_us - last_log_us >= UINT64_C(1000000)) {
    ESP_LOGI(TAG,
      "FAN_CONTROL channel=%u status=%u target_rpm=%" PRIu32
      " measured_rpm=%" PRIu32 " tach_valid=%u duty_bp=%u",
      (unsigned)channel, (unsigned)output.status, output.target_rpm,
      output.measured_rpm, output.measured_rpm_valid ? 1u : 0u,
      (unsigned)output.commanded_duty_bp);
   }
  }

  esp_err_t error = fan_mcpwm_apply_duties(duties, FAN_HUB_MAX_CHANNELS);
  if (error != ESP_OK) {
   ESP_LOGE(TAG, "duty update failed (%s); attempting configured fallback", esp_err_to_name(error));
   for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel)
    duties[channel] = CONFIG_FAN_CONTROLLER_FAIL_SAFE_DUTY_BP;
   error = fan_mcpwm_apply_duties(duties, FAN_HUB_MAX_CHANNELS);
   if (error != ESP_OK) ESP_LOGE(TAG, "fallback PWM update failed (%s)", esp_err_to_name(error));
  }
  if (now_us - last_log_us >= UINT64_C(1000000)) last_log_us = now_us;
  vTaskDelayUntil(&last_wake, wait_ticks);
 }
}
#endif

void app_main(void)
{
 ESP_LOGI(TAG, "FAN_HUB_BOOT target=esp32s3-supermini channels=%u", FAN_HUB_MAX_CHANNELS);
 for (uint8_t channel = 0; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
  uint16_t phase = 0u;
  if (fan_phase_stagger(FAN_HUB_MAX_CHANNELS, channel, 0u, &phase) != 0) return;
  ESP_LOGI(TAG, "FAN_PHASE_PLAN channel=%u phase_q16=0x%04x",
           (unsigned)channel, (unsigned)phase);
 }

#if CONFIG_FAN_CONTROLLER_ENABLE
 if (validate_controller_profile() != 0) {
  ESP_LOGE(TAG, "invalid SuperMini/fan electrical profile; outputs remain disabled");
  return;
 }
 if (initialize_controllers((uint64_t)esp_timer_get_time()) != 0) return;

 const fan_tach_config_t tach = {
  .channel_count = FAN_HUB_MAX_CHANNELS,
  .gpio_num = {CONFIG_FAN_TACH_GPIO_0, CONFIG_FAN_TACH_GPIO_1,
               CONFIG_FAN_TACH_GPIO_2, CONFIG_FAN_TACH_GPIO_3},
  .queue_depth = CONFIG_FAN_TACH_CAPTURE_QUEUE_DEPTH
 };
 esp_err_t error = fan_tach_init(&tach);
 if (error != ESP_OK) {
  ESP_LOGE(TAG, "tach capture init failed: %s", esp_err_to_name(error));
  return;
 }
 s_capture_hz = fan_tach_resolution_hz();
 s_capture_epoch_us = (uint64_t)esp_timer_get_time();
 if (s_capture_hz == 0u) return;

 error = fan_mcpwm_init();
 if (error != ESP_OK) {
  ESP_LOGE(TAG, "MCPWM init failed: %s", esp_err_to_name(error));
  return;
 }
 if (xTaskCreate(fan_controller_task, "fan_controller", 6144, NULL, 8, NULL) != pdPASS) {
  ESP_LOGE(TAG, "controller task creation failed");
  return;
 }
 ESP_LOGW(TAG, "FAN_HUB_READY channels=4 outputs=enabled controller=closed-loop capture_hz=%" PRIu32,
          s_capture_hz);
#elif CONFIG_FAN_PWM_OUTPUT_ENABLE
 const esp_err_t pwm_error = fan_mcpwm_init();
 if (pwm_error != ESP_OK) {
  ESP_LOGE(TAG, "MCPWM init failed: %s", esp_err_to_name(pwm_error));
  return;
 }
 ESP_LOGW(TAG, "FAN_HUB_READY channels=%u outputs=enabled controller=disabled",
          (unsigned)CONFIG_FAN_PWM_CHANNEL_COUNT);
#else
 ESP_LOGW(TAG, "FAN_HUB_READY channels=%u outputs=disabled reason=hardware-profile-pending",
          FAN_HUB_MAX_CHANNELS);
#endif

 for (;;) vTaskDelay(pdMS_TO_TICKS(1000));
}
