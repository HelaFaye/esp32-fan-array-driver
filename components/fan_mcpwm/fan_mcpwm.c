#include "fan_mcpwm.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "driver/mcpwm_prelude.h"
#include "esp_rom_sys.h"
#include "soc/soc_caps.h"

#if !SOC_MCPWM_SUPPORTED
#error "fan_mcpwm requires an SoC with MCPWM support"
#endif

#if CONFIG_FAN_PWM_OUTPUT_ENABLE
/* ESP-IDF omits disabled bool options from sdkconfig.h, so a disabled option
   cannot be used as a value. Map each one to an explicit 0/1 here. */
#if CONFIG_FAN_PWM_INVERT_OUTPUT
#define FAN_MCPWM_INVERT_OUTPUT 1u
#else
#define FAN_MCPWM_INVERT_OUTPUT 0u
#endif
#if CONFIG_FAN_PWM_OPEN_DRAIN
#define FAN_MCPWM_OPEN_DRAIN 1u
#else
#define FAN_MCPWM_OPEN_DRAIN 0u
#endif

typedef struct {
    mcpwm_timer_handle_t timer;
    mcpwm_oper_handle_t oper;
    mcpwm_cmpr_handle_t comparator;
    mcpwm_gen_handle_t generator;
} fan_mcpwm_channel_t;

static fan_mcpwm_channel_t s_channels[FAN_HUB_MAX_CHANNELS];
static mcpwm_sync_handle_t s_gpio_sync[SOC_MCPWM_GROUPS];
static uint8_t s_channel_count;
static uint32_t s_period_ticks;
static bool s_initialized;

static int channel_gpio(uint8_t channel)
{
    static const int gpio_map[FAN_HUB_MAX_CHANNELS] = {
        CONFIG_FAN_PWM_GPIO_0,
        CONFIG_FAN_PWM_GPIO_1,
        CONFIG_FAN_PWM_GPIO_2,
        CONFIG_FAN_PWM_GPIO_3
    };
    return channel < FAN_HUB_MAX_CHANNELS ? gpio_map[channel] : -1;
}

static esp_err_t validate_hardware_profile(void)
{
    if (CONFIG_FAN_PWM_CHANNEL_COUNT < 3 ||
        CONFIG_FAN_PWM_CHANNEL_COUNT > FAN_HUB_MAX_CHANNELS) {
        return ESP_ERR_INVALID_ARG;
    }
    if (CONFIG_FAN_PWM_FREQUENCY_HZ <= 0 ||
        CONFIG_FAN_PWM_RESOLUTION_HZ <= 0 ||
        (CONFIG_FAN_PWM_RESOLUTION_HZ % CONFIG_FAN_PWM_FREQUENCY_HZ) != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (CONFIG_FAN_PWM_BOOT_DUTY_BP <= 0 ||
        CONFIG_FAN_PWM_BOOT_DUTY_BP > FAN_PWM_MAX_DUTY_BP) {
        return ESP_ERR_INVALID_ARG;
    }

    const uint32_t period =
        (uint32_t)(CONFIG_FAN_PWM_RESOLUTION_HZ / CONFIG_FAN_PWM_FREQUENCY_HZ);
    if (period < 2u || period > 65535u) {
        return ESP_ERR_INVALID_ARG;
    }
    const uint32_t minimum_duty_bp = (FAN_PWM_MAX_DUTY_BP + period - 1u) / period;
    if ((uint32_t)CONFIG_FAN_PWM_BOOT_DUTY_BP < minimum_duty_bp) {
        return ESP_ERR_INVALID_ARG;
    }
    if (CONFIG_FAN_PWM_SYNC_GPIO < 0 || CONFIG_FAN_PWM_SYNC_GPIO > 48) {
        return ESP_ERR_INVALID_ARG;
    }

    for (uint8_t channel = 0; channel < CONFIG_FAN_PWM_CHANNEL_COUNT; ++channel) {
        const int pin = channel_gpio(channel);
        if (pin < 0 || pin > 48 || pin == CONFIG_FAN_PWM_SYNC_GPIO) {
            return ESP_ERR_INVALID_ARG;
        }
        for (uint8_t other = 0; other < channel; ++other) {
            if (pin == channel_gpio(other)) {
                return ESP_ERR_INVALID_ARG;
            }
        }
    }
    return ESP_OK;
}

static esp_err_t pulse_shared_sync(void)
{
    esp_err_t err = gpio_set_level(CONFIG_FAN_PWM_SYNC_GPIO, 0);
    if (err != ESP_OK) {
        return err;
    }
    esp_rom_delay_us(1);
    err = gpio_set_level(CONFIG_FAN_PWM_SYNC_GPIO, 1);
    if (err != ESP_OK) {
        return err;
    }
    esp_rom_delay_us(1);
    return gpio_set_level(CONFIG_FAN_PWM_SYNC_GPIO, 0);
}

static esp_err_t create_sync_sources(void)
{
    gpio_config_t gpio_configure = {
        .pin_bit_mask = UINT64_C(1) << CONFIG_FAN_PWM_SYNC_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    esp_err_t err = gpio_config(&gpio_configure);
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_set_level(CONFIG_FAN_PWM_SYNC_GPIO, 0);
    if (err != ESP_OK) {
        return err;
    }

    const uint8_t groups_used = (CONFIG_FAN_PWM_CHANNEL_COUNT + 2u) / 3u;
    for (uint8_t group = 0; group < groups_used; ++group) {
        const mcpwm_gpio_sync_src_config_t sync_config = {
            .group_id = group,
            .gpio_num = CONFIG_FAN_PWM_SYNC_GPIO,
            .flags = {
                .active_neg = 0,
                .io_loop_back = 1,
                .pull_up = 0,
                .pull_down = 0
            }
        };
        err = mcpwm_new_gpio_sync_src(&sync_config, &s_gpio_sync[group]);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

static esp_err_t create_channel(uint8_t channel)
{
    const uint8_t group = channel / 3u;

    const mcpwm_timer_config_t timer_config = {
        .group_id = group,
        .clk_src = MCPWM_TIMER_CLK_SRC_DEFAULT,
        .resolution_hz = CONFIG_FAN_PWM_RESOLUTION_HZ,
        .count_mode = MCPWM_TIMER_COUNT_MODE_UP,
        .period_ticks = s_period_ticks,
        .intr_priority = 0
    };
    esp_err_t err = mcpwm_new_timer(&timer_config, &s_channels[channel].timer);
    if (err != ESP_OK) {
        return err;
    }

    const mcpwm_operator_config_t operator_config = {
        .group_id = group,
        .intr_priority = 0
    };
    err = mcpwm_new_operator(&operator_config, &s_channels[channel].oper);
    if (err != ESP_OK) {
        return err;
    }
    err = mcpwm_operator_connect_timer(
        s_channels[channel].oper, s_channels[channel].timer);
    if (err != ESP_OK) {
        return err;
    }

    const mcpwm_comparator_config_t comparator_config = {
        .intr_priority = 0,
        .flags = {
            .update_cmp_on_tez = 1,
            .update_cmp_on_tep = 0,
            .update_cmp_on_sync = 1
        }
    };
    err = mcpwm_new_comparator(
        s_channels[channel].oper, &comparator_config,
        &s_channels[channel].comparator);
    if (err != ESP_OK) {
        return err;
    }

    const mcpwm_generator_config_t generator_config = {
        .gen_gpio_num = channel_gpio(channel),
        .flags = {
            .invert_pwm = FAN_MCPWM_INVERT_OUTPUT,
            .io_loop_back = 0,
            .io_od_mode = FAN_MCPWM_OPEN_DRAIN,
            .pull_up = 0,
            .pull_down = 0
        }
    };
    err = mcpwm_new_generator(
        s_channels[channel].oper, &generator_config,
        &s_channels[channel].generator);
    if (err != ESP_OK) {
        return err;
    }

    err = mcpwm_generator_set_action_on_timer_event(
        s_channels[channel].generator,
        MCPWM_GEN_TIMER_EVENT_ACTION(
            MCPWM_TIMER_DIRECTION_UP, MCPWM_TIMER_EVENT_EMPTY,
            MCPWM_GEN_ACTION_HIGH));
    if (err != ESP_OK) {
        return err;
    }
    err = mcpwm_generator_set_action_on_compare_event(
        s_channels[channel].generator,
        MCPWM_GEN_COMPARE_EVENT_ACTION(
            MCPWM_TIMER_DIRECTION_UP, s_channels[channel].comparator,
            MCPWM_GEN_ACTION_LOW));
    if (err != ESP_OK) {
        return err;
    }

    const mcpwm_timer_sync_phase_config_t phase_config = {
        .sync_src = s_gpio_sync[group],
        .count_value = 0,
        .direction = MCPWM_TIMER_DIRECTION_UP
    };
    err = mcpwm_timer_set_phase_on_sync(
        s_channels[channel].timer, &phase_config);
    return err;
}

static esp_err_t enable_timers(void)
{
    for (uint8_t channel = 0; channel < s_channel_count; ++channel) {
        esp_err_t err = mcpwm_timer_enable(s_channels[channel].timer);
        if (err != ESP_OK) {
            return err;
        }
    }
    for (uint8_t channel = 0; channel < s_channel_count; ++channel) {
        esp_err_t err = mcpwm_timer_start_stop(
            s_channels[channel].timer, MCPWM_TIMER_START_NO_STOP);
        if (err != ESP_OK) {
            return err;
        }
    }
    return ESP_OK;
}

static esp_err_t apply_profiles_internal(
    const fan_pwm_profile_t *profiles, uint8_t channel_count)
{
    if (profiles == NULL || channel_count != s_channel_count) {
        return ESP_ERR_INVALID_ARG;
    }

    uint32_t phase_ticks[FAN_HUB_MAX_CHANNELS] = {0};
    uint32_t high_ticks[FAN_HUB_MAX_CHANNELS] = {0};

    /* Validate the complete transaction before changing any timer or
       comparator shadow register. The MCPWM compare API accepts values only
       up to period-1. Exact 0% and 100% require a separately reviewed force/
       output-gating path, so this backend deliberately rejects both rather
       than producing a narrow glitch or silently approximating full scale. */
    for (uint8_t channel = 0; channel < channel_count; ++channel) {
        const fan_pwm_profile_t *profile = &profiles[channel];
        if (profile->period_ticks != s_period_ticks ||
            profile->duty_bp == 0u ||
            profile->duty_bp >= FAN_PWM_MAX_DUTY_BP) {
            return ESP_ERR_INVALID_ARG;
        }
        if (fan_pwm_profile_ticks(profile, &phase_ticks[channel],
                                  &high_ticks[channel]) != 0) {
            return ESP_ERR_INVALID_ARG;
        }
        if (phase_ticks[channel] >= s_period_ticks ||
            high_ticks[channel] == 0u ||
            high_ticks[channel] >= s_period_ticks) {
            return ESP_ERR_INVALID_ARG;
        }
    }

    /* All profiles are valid. Stage the complete group update before pulsing
       the shared sync edge, so no channel is committed ahead of another. */
    for (uint8_t channel = 0; channel < channel_count; ++channel) {
        /* The timer counter is loaded on the sync edge. To make the next
           counter-zero/rising edge occur at the requested phase, load
           period-minus-phase. This is waveform phase, not rotor position. */
        const uint32_t reload_value =
            phase_ticks[channel] == 0u
                ? 0u : s_period_ticks - phase_ticks[channel];
        const mcpwm_timer_sync_phase_config_t phase_config = {
            .sync_src = s_gpio_sync[channel / 3u],
            .count_value = reload_value,
            .direction = MCPWM_TIMER_DIRECTION_UP
        };

        esp_err_t err = mcpwm_timer_set_phase_on_sync(
            s_channels[channel].timer, &phase_config);
        if (err != ESP_OK) {
            return err;
        }
        err = mcpwm_comparator_set_compare_value(
            s_channels[channel].comparator, high_ticks[channel]);
        if (err != ESP_OK) {
            return err;
        }
    }

    /* Comparator shadow registers and local timers commit on this same edge. */
    return pulse_shared_sync();
}
#endif /* CONFIG_FAN_PWM_OUTPUT_ENABLE */

esp_err_t fan_mcpwm_init(void)
{
#if !CONFIG_FAN_PWM_OUTPUT_ENABLE
    return ESP_OK;
#else
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = validate_hardware_profile();
    if (err != ESP_OK) {
        return err;
    }

    s_channel_count = CONFIG_FAN_PWM_CHANNEL_COUNT;
    s_period_ticks =
        (uint32_t)(CONFIG_FAN_PWM_RESOLUTION_HZ / CONFIG_FAN_PWM_FREQUENCY_HZ);

    err = create_sync_sources();
    if (err != ESP_OK) {
        return err;
    }

    for (uint8_t channel = 0; channel < s_channel_count; ++channel) {
        err = create_channel(channel);
        if (err != ESP_OK) {
            return err;
        }
    }
    err = enable_timers();
    if (err != ESP_OK) {
        return err;
    }

    fan_pwm_profile_t initial[FAN_HUB_MAX_CHANNELS] = {0};
    for (uint8_t channel = 0; channel < s_channel_count; ++channel) {
        uint16_t phase = 0;
        if (fan_phase_stagger(s_channel_count, channel, 0, &phase) != 0) {
            return ESP_ERR_INVALID_ARG;
        }
        initial[channel].period_ticks = s_period_ticks;
        initial[channel].duty_bp = CONFIG_FAN_PWM_BOOT_DUTY_BP;
        initial[channel].phase_q16 = phase;
    }

    err = apply_profiles_internal(initial, s_channel_count);
    if (err == ESP_OK) {
        s_initialized = true;
    }
    return err;
#endif
}

esp_err_t fan_mcpwm_apply(const fan_pwm_profile_t *profiles, uint8_t channel_count)
{
#if !CONFIG_FAN_PWM_OUTPUT_ENABLE
    (void)profiles;
    (void)channel_count;
    return ESP_ERR_INVALID_STATE;
#else
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    return apply_profiles_internal(profiles, channel_count);
#endif
}

esp_err_t fan_mcpwm_apply_duties(const uint16_t *duty_bp, uint8_t channel_count)
{
#if !CONFIG_FAN_PWM_OUTPUT_ENABLE
    (void)duty_bp;
    (void)channel_count;
    return ESP_ERR_INVALID_STATE;
#else
    if (!s_initialized) return ESP_ERR_INVALID_STATE;
    if (duty_bp == NULL || channel_count != s_channel_count) return ESP_ERR_INVALID_ARG;

    uint32_t compare_values[FAN_HUB_MAX_CHANNELS] = {0};
    for (uint8_t channel = 0; channel < channel_count; ++channel) {
        if (duty_bp[channel] == 0u || duty_bp[channel] >= FAN_PWM_MAX_DUTY_BP) {
            return ESP_ERR_INVALID_ARG;
        }
        compare_values[channel] =
            (uint32_t)(((uint64_t)s_period_ticks * duty_bp[channel]) / FAN_PWM_MAX_DUTY_BP);
        if (compare_values[channel] == 0u || compare_values[channel] >= s_period_ticks) {
            return ESP_ERR_INVALID_ARG;
        }
    }

    /* Validate the complete set before writing any comparator. Unlike a phase
       update, this path does not re-sync timers; each shadow commits at TEZ. */
    for (uint8_t channel = 0; channel < channel_count; ++channel) {
        esp_err_t error = mcpwm_comparator_set_compare_value(
            s_channels[channel].comparator, compare_values[channel]);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
#endif
}
