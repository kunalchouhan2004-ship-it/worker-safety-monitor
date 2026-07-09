#include "alarm.h"
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(alarm, LOG_LEVEL_INF);

static const struct gpio_dt_spec led_warn =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_warn), gpios);
static const struct gpio_dt_spec led_ok =
    GPIO_DT_SPEC_GET(DT_ALIAS(led_ok), gpios);
static const struct pwm_dt_spec buzzer =
    PWM_DT_SPEC_GET(DT_ALIAS(buzzer_pwm));

#define BUZZER_FREQ_WARNING   1000
#define BUZZER_FREQ_CRITICAL  2500
#define BUZZER_OFF               0

static K_MUTEX_DEFINE(alarm_mutex);
static alarm_type_t active_alarms = ALARM_NONE;

/*
 * NEW: Track severity for each alarm type independently
 * So we always know the highest active severity
 */
static alarm_severity_t severity_gas   = ALARM_SEVERITY_WARNING;
static alarm_severity_t severity_heart = ALARM_SEVERITY_WARNING;
static alarm_severity_t severity_fall  = ALARM_SEVERITY_WARNING;

static void buzzer_set_freq(uint32_t freq_hz)
{
    if (freq_hz == BUZZER_OFF) {
        pwm_set_dt(&buzzer, 0, 0);
        return;
    }
    uint32_t period = 1000000000U / freq_hz;
    pwm_set_dt(&buzzer, period, period / 2);
}

/*
 * NEW: Scan all active alarms and find the highest severity
 * Then set buzzer frequency accordingly
 */
static void update_buzzer(void)
{
    if (active_alarms == ALARM_NONE) {
        buzzer_set_freq(BUZZER_OFF);
        return;
    }

    bool any_critical = false;

    if ((active_alarms & ALARM_GAS) &&
        severity_gas == ALARM_SEVERITY_CRITICAL) {
        any_critical = true;
    }

    if ((active_alarms & ALARM_HEART) &&
        severity_heart == ALARM_SEVERITY_CRITICAL) {
        any_critical = true;
    }

    if ((active_alarms & ALARM_FALL) &&
        severity_fall == ALARM_SEVERITY_CRITICAL) {
        any_critical = true;
    }

    if (any_critical) {
        buzzer_set_freq(BUZZER_FREQ_CRITICAL);
        LOG_DBG("Buzzer: CRITICAL (2500Hz)");
    } else {
        buzzer_set_freq(BUZZER_FREQ_WARNING);
        LOG_DBG("Buzzer: WARNING (1000Hz)");
    }
}

int alarm_init(void)
{
    if (!device_is_ready(led_warn.port)) return -ENODEV;
    if (!device_is_ready(led_ok.port))   return -ENODEV;
    if (!device_is_ready(buzzer.dev))    return -ENODEV;

    int ret = gpio_pin_configure_dt(&led_warn, GPIO_OUTPUT_INACTIVE);
    if (ret < 0) return ret;

    ret = gpio_pin_configure_dt(&led_ok, GPIO_OUTPUT_ACTIVE);
    if (ret < 0) return ret;

    buzzer_set_freq(BUZZER_OFF);

    LOG_INF("Alarm module initialized successfully");
    LOG_INF("Green LED ON - System monitoring active");
    return 0;
}

void alarm_set(alarm_type_t type, alarm_severity_t severity)
{
    k_mutex_lock(&alarm_mutex, K_FOREVER);

    /* Mark alarm as active */
    active_alarms |= type;

    /* Store severity for this specific alarm type */
    if (type & ALARM_GAS)   severity_gas   = severity;
    if (type & ALARM_HEART) severity_heart = severity;
    if (type & ALARM_FALL)  severity_fall  = severity;

    /* Set LEDs */
    gpio_pin_set_dt(&led_warn, 1);
    gpio_pin_set_dt(&led_ok,   0);

    /* Set buzzer based on HIGHEST active severity */
    update_buzzer();

    LOG_WRN("%s ALARM SET: type=0x%02X",
            severity == ALARM_SEVERITY_CRITICAL ? "CRITICAL" : "WARNING",
            type);

    k_mutex_unlock(&alarm_mutex);
}

void alarm_clear(alarm_type_t type)
{
    k_mutex_lock(&alarm_mutex, K_FOREVER);

    /* Remove alarm from active set */
    active_alarms &= ~type;

    /* Reset severity for cleared alarm type */
    if (type & ALARM_GAS)   severity_gas   = ALARM_SEVERITY_WARNING;
    if (type & ALARM_HEART) severity_heart = ALARM_SEVERITY_WARNING;
    if (type & ALARM_FALL)  severity_fall  = ALARM_SEVERITY_WARNING;

    if (active_alarms == ALARM_NONE) {
        /* All alarms cleared — return to normal */
        buzzer_set_freq(BUZZER_OFF);
        gpio_pin_set_dt(&led_warn, 0);
        gpio_pin_set_dt(&led_ok,   1);
        LOG_INF("All alarms cleared - System normal");
    } else {
        /* Other alarms still active — recalculate buzzer */
        update_buzzer();
        LOG_INF("Alarm 0x%02X cleared - remaining: 0x%02X",
                type, active_alarms);
    }

    k_mutex_unlock(&alarm_mutex);
}

alarm_type_t alarm_get_active(void)
{
    k_mutex_lock(&alarm_mutex, K_FOREVER);
    alarm_type_t current = active_alarms;
    k_mutex_unlock(&alarm_mutex);
    return current;
}