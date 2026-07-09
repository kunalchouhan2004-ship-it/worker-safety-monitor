#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "alarm.h"
#include "gas_sensor.h"
#include "heart_rate.h"
#include "ble_alert.h"
#include "fall_detect.h"

LOG_MODULE_REGISTER(main, LOG_LEVEL_INF);

/* ══════════════════════════════════════════
 * Thread Configuration
 * ══════════════════════════════════════════ */
#define GAS_STACK_SIZE    2048
#define HR_STACK_SIZE     8192
#define FALL_STACK_SIZE   2048

#define GAS_PRIORITY      3
#define HR_PRIORITY       4
#define FALL_PRIORITY     3

#define GAS_POLL_MS       500
#define HR_POLL_MS       1000
#define FALL_POLL_MS       50
#define HEALTH_LOG_MS    2000

#define HR_ALARM_THRESHOLD  3
#define GAS_ALARM_THRESHOLD 1

/* ══════════════════════════════════════════
 * Thread Stacks and Handles
 * ══════════════════════════════════════════ */
K_THREAD_STACK_DEFINE(gas_stack,  GAS_STACK_SIZE);
K_THREAD_STACK_DEFINE(hr_stack,   HR_STACK_SIZE);
K_THREAD_STACK_DEFINE(fall_stack, FALL_STACK_SIZE);

static struct k_thread gas_thread;
static struct k_thread hr_thread;
static struct k_thread fall_thread;

/* ══════════════════════════════════════════
 * Shared State (mutex protected)
 * ══════════════════════════════════════════ */
static K_MUTEX_DEFINE(state_mutex);

static struct {
    gas_reading_t  gas;
    hr_reading_t   hr;
    fall_reading_t fall;
} sensor_state;

/* ══════════════════════════════════════════
 * Forward Declarations
 * ══════════════════════════════════════════ */
static void build_ble_payload(ble_alert_payload_t *p);
static void gas_thread_fn(void *a, void *b, void *c);
static void hr_thread_fn(void *a, void *b, void *c);
static void fall_thread_fn(void *a, void *b, void *c);

/* ══════════════════════════════════════════
 * BLE Payload Builder
 * ══════════════════════════════════════════ */
static void build_ble_payload(ble_alert_payload_t *p)
{
    memset(p, 0, sizeof(*p));

    k_mutex_lock(&state_mutex, K_FOREVER);

    p->hr_bpm   = (uint8_t)sensor_state.hr.bpm;
    p->spo2_pct = sensor_state.hr.spo2_pct;

    p->h2s_mv   = (int16_t)sensor_state.gas.h2s.raw_mv;
    p->mq135_mv = (int16_t)sensor_state.gas.mq135.raw_mv;
    p->mq7_mv   = (int16_t)sensor_state.gas.mq7.raw_mv;

    k_mutex_unlock(&state_mutex);
}

/* ══════════════════════════════════════════
 * Gas Sensor Thread
 * ══════════════════════════════════════════ */
static void gas_thread_fn(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    LOG_INF("Gas monitor thread started");

    uint8_t h2s_danger_count   = 0;
    uint8_t h2s_warn_count     = 0;
    uint8_t mq135_danger_count = 0;
    uint8_t mq135_warn_count   = 0;
    uint8_t mq7_danger_count   = 0;
    uint8_t mq7_warn_count     = 0;

    while (true) {
        gas_reading_t reading;

        if (gas_sensor_read(&reading) == 0) {
            k_mutex_lock(&state_mutex, K_FOREVER);
            sensor_state.gas = reading;
            k_mutex_unlock(&state_mutex);

            if (reading.warmup_complete) {
                ble_alert_payload_t p;
                build_ble_payload(&p);

                /* ── H2S Processing ── */
                if (reading.h2s.is_critical) {
                    h2s_danger_count++;
                    h2s_warn_count = 0;
                    if (h2s_danger_count >= GAS_ALARM_THRESHOLD) {
                        alarm_set(ALARM_GAS,
                                  ALARM_SEVERITY_CRITICAL);
                        ble_alert_send(BLE_ALERT_H2S_CRITICAL,
                                       &p);
                        LOG_ERR("H2S CRITICAL: %d mV",
                                reading.h2s.raw_mv);
                    } else {
                        LOG_WRN("H2S critical reading %d/%d: "
                                "%d mV",
                                h2s_danger_count,
                                GAS_ALARM_THRESHOLD,
                                reading.h2s.raw_mv);
                    }
                } else if (reading.h2s.is_dangerous) {
                    h2s_danger_count++;
                    h2s_warn_count = 0;
                    if (h2s_danger_count >= GAS_ALARM_THRESHOLD) {
                        alarm_set(ALARM_GAS,
                                  ALARM_SEVERITY_CRITICAL);
                        ble_alert_send(BLE_ALERT_H2S_DANGER, &p);
                        LOG_WRN("H2S DANGER: %d mV",
                                reading.h2s.raw_mv);
                    } else {
                        LOG_WRN("H2S danger reading %d/%d: "
                                "%d mV",
                                h2s_danger_count,
                                GAS_ALARM_THRESHOLD,
                                reading.h2s.raw_mv);
                    }
                } else if (reading.h2s.is_warning) {
                    h2s_warn_count++;
                    h2s_danger_count = 0;
                    if (h2s_warn_count >= GAS_ALARM_THRESHOLD) {
                        alarm_set(ALARM_GAS,
                                  ALARM_SEVERITY_WARNING);
                        ble_alert_send(BLE_ALERT_H2S_WARNING,
                                       &p);
                        LOG_WRN("H2S WARNING: %d mV",
                                reading.h2s.raw_mv);
                    } else {
                        LOG_WRN("H2S warn reading %d/%d: %d mV",
                                h2s_warn_count,
                                GAS_ALARM_THRESHOLD,
                                reading.h2s.raw_mv);
                    }
                } else {
                    h2s_danger_count = 0;
                    h2s_warn_count   = 0;
                }

                /* ── MQ135 Processing ── */
                if (reading.mq135.is_dangerous) {
                    mq135_danger_count++;
                    mq135_warn_count = 0;
                    if (mq135_danger_count >=
                        GAS_ALARM_THRESHOLD) {
                        alarm_set(ALARM_GAS,
                                  ALARM_SEVERITY_CRITICAL);
                        ble_alert_send(BLE_ALERT_MQ135_DANGER,
                                       &p);
                        LOG_WRN("MQ135 DANGER: %d mV",
                                reading.mq135.raw_mv);
                    } else {
                        LOG_WRN("MQ135 danger reading %d/%d: "
                                "%d mV",
                                mq135_danger_count,
                                GAS_ALARM_THRESHOLD,
                                reading.mq135.raw_mv);
                    }
                } else if (reading.mq135.is_warning) {
                    mq135_warn_count++;
                    mq135_danger_count = 0;
                    if (mq135_warn_count >=
                        GAS_ALARM_THRESHOLD) {
                        alarm_set(ALARM_GAS,
                                  ALARM_SEVERITY_WARNING);
                        ble_alert_send(BLE_ALERT_MQ135_WARNING,
                                       &p);
                        LOG_WRN("MQ135 WARNING: %d mV",
                                reading.mq135.raw_mv);
                    } else {
                        LOG_WRN("MQ135 warn reading %d/%d: "
                                "%d mV",
                                mq135_warn_count,
                                GAS_ALARM_THRESHOLD,
                                reading.mq135.raw_mv);
                    }
                } else {
                    mq135_danger_count = 0;
                    mq135_warn_count   = 0;
                }

                /* ── MQ7 Processing ── */
                if (reading.mq7.is_dangerous) {
                    mq7_danger_count++;
                    mq7_warn_count = 0;
                    if (mq7_danger_count >=
                        GAS_ALARM_THRESHOLD) {
                        alarm_set(ALARM_GAS,
                                  ALARM_SEVERITY_CRITICAL);
                        ble_alert_send(BLE_ALERT_MQ7_DANGER,
                                       &p);
                        LOG_WRN("MQ7 CO DANGER: %d mV",
                                reading.mq7.raw_mv);
                    } else {
                        LOG_WRN("MQ7 danger reading %d/%d: "
                                "%d mV",
                                mq7_danger_count,
                                GAS_ALARM_THRESHOLD,
                                reading.mq7.raw_mv);
                    }
                } else if (reading.mq7.is_warning) {
                    mq7_warn_count++;
                    mq7_danger_count = 0;
                    if (mq7_warn_count >= GAS_ALARM_THRESHOLD) {
                        alarm_set(ALARM_GAS,
                                  ALARM_SEVERITY_WARNING);
                        ble_alert_send(BLE_ALERT_MQ7_WARNING,
                                       &p);
                        LOG_WRN("MQ7 CO WARNING: %d mV",
                                reading.mq7.raw_mv);
                    } else {
                        LOG_WRN("MQ7 warn reading %d/%d: "
                                "%d mV",
                                mq7_warn_count,
                                GAS_ALARM_THRESHOLD,
                                reading.mq7.raw_mv);
                    }
                } else {
                    mq7_danger_count = 0;
                    mq7_warn_count   = 0;
                }

                /* ── Clear alarm when ALL safe ── */
                bool all_sensors_safe =
                    !reading.h2s.is_warning   &&
                    !reading.mq135.is_warning &&
                    !reading.mq7.is_warning;

                bool all_counters_zero =
                    (h2s_danger_count   == 0) &&
                    (h2s_warn_count     == 0) &&
                    (mq135_danger_count == 0) &&
                    (mq135_warn_count   == 0) &&
                    (mq7_danger_count   == 0) &&
                    (mq7_warn_count     == 0);

                if (all_sensors_safe && all_counters_zero) {
                    if (alarm_get_active() & ALARM_GAS) {
                        alarm_clear(ALARM_GAS);
                        LOG_INF("All gas sensors safe "
                                "- alarm cleared");
                    }
                }

            } else {
                LOG_INF("Gas warmup: %u sec remaining",
                        gas_sensor_warmup_remaining());
            }
        }
        k_msleep(GAS_POLL_MS);
    }
}

/* ══════════════════════════════════════════
 * Heart Rate Thread
 * ══════════════════════════════════════════ */
static void hr_thread_fn(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    LOG_INF("Heart rate monitor thread started");

    uint8_t low_crit_count  = 0;
    uint8_t low_warn_count  = 0;
    uint8_t high_crit_count = 0;
    uint8_t high_warn_count = 0;
    uint8_t spo2_crit_count = 0;
    uint8_t spo2_warn_count = 0;

    while (true) {
        hr_reading_t reading;

        if (heart_rate_read(&reading) == 0) {
            k_mutex_lock(&state_mutex, K_FOREVER);
            sensor_state.hr = reading;
            k_mutex_unlock(&state_mutex);

            if (reading.finger_detected) {
                ble_alert_payload_t p;
                build_ble_payload(&p);

                /* ── Heart Rate Status ── */
                switch (reading.hr_status) {
                case HR_STATUS_LOW_CRIT:
                    low_crit_count++;
                    low_warn_count = high_crit_count =
                        high_warn_count = 0;
                    if (low_crit_count >=
                        HR_ALARM_THRESHOLD) {
                        alarm_set(ALARM_HEART,
                                  ALARM_SEVERITY_CRITICAL);
                        ble_alert_send(
                            BLE_ALERT_HR_LOW_CRITICAL, &p);
                        LOG_ERR("HR CRITICAL LOW: %u BPM",
                                reading.bpm);
                    } else {
                        LOG_WRN("HR low crit reading %d/%d: "
                                "%u BPM",
                                low_crit_count,
                                HR_ALARM_THRESHOLD,
                                reading.bpm);
                    }
                    break;

                case HR_STATUS_LOW_WARN:
                    low_warn_count++;
                    low_crit_count = high_crit_count =
                        high_warn_count = 0;
                    if (low_warn_count >=
                        HR_ALARM_THRESHOLD) {
                        alarm_set(ALARM_HEART,
                                  ALARM_SEVERITY_WARNING);
                        ble_alert_send(
                            BLE_ALERT_HR_LOW_WARNING, &p);
                        LOG_WRN("HR WARNING LOW: %u BPM",
                                reading.bpm);
                    } else {
                        LOG_WRN("HR low warn reading %d/%d: "
                                "%u BPM",
                                low_warn_count,
                                HR_ALARM_THRESHOLD,
                                reading.bpm);
                    }
                    break;

                case HR_STATUS_HIGH_CRIT:
                    high_crit_count++;
                    high_warn_count = low_crit_count =
                        low_warn_count = 0;
                    if (high_crit_count >=
                        HR_ALARM_THRESHOLD) {
                        alarm_set(ALARM_HEART,
                                  ALARM_SEVERITY_CRITICAL);
                        ble_alert_send(
                            BLE_ALERT_HR_HIGH_CRITICAL, &p);
                        LOG_ERR("HR CRITICAL HIGH: %u BPM",
                                reading.bpm);
                    } else {
                        LOG_WRN("HR high crit reading %d/%d: "
                                "%u BPM",
                                high_crit_count,
                                HR_ALARM_THRESHOLD,
                                reading.bpm);
                    }
                    break;

                case HR_STATUS_HIGH_WARN:
                    high_warn_count++;
                    high_crit_count = low_crit_count =
                        low_warn_count = 0;
                    if (high_warn_count >=
                        HR_ALARM_THRESHOLD) {
                        alarm_set(ALARM_HEART,
                                  ALARM_SEVERITY_WARNING);
                        ble_alert_send(
                            BLE_ALERT_HR_HIGH_WARNING, &p);
                        LOG_WRN("HR WARNING HIGH: %u BPM",
                                reading.bpm);
                    } else {
                        LOG_WRN("HR high warn reading %d/%d: "
                                "%u BPM",
                                high_warn_count,
                                HR_ALARM_THRESHOLD,
                                reading.bpm);
                    }
                    break;

                case HR_STATUS_NORMAL:
                    low_crit_count  = 0;
                    low_warn_count  = 0;
                    high_crit_count = 0;
                    high_warn_count = 0;
                    alarm_clear(ALARM_HEART);
                    LOG_INF("HR normal: %u BPM SpO2:%u%%",
                            reading.bpm, reading.spo2_pct);
                    break;

                default:
                    break;
                }

                /* ── SpO2 Status ── */
                switch (reading.spo2_status) {
                case SPO2_STATUS_LOW_CRIT:
                    spo2_crit_count++;
                    spo2_warn_count = 0;
                    if (spo2_crit_count >=
                        HR_ALARM_THRESHOLD) {
                        alarm_set(ALARM_HEART,
                                  ALARM_SEVERITY_CRITICAL);
                        ble_alert_send(BLE_ALERT_SPO2_LOW,
                                       &p);
                        LOG_ERR("SpO2 CRITICAL: %u%% "
                                "- ALARM ACTIVATED",
                                reading.spo2_pct);
                    } else {
                        LOG_WRN("SpO2 critical reading "
                                "%d/%d: %u%%",
                                spo2_crit_count,
                                HR_ALARM_THRESHOLD,
                                reading.spo2_pct);
                    }
                    break;

                case SPO2_STATUS_LOW_WARN:
                    spo2_warn_count++;
                    spo2_crit_count = 0;
                    if (spo2_warn_count >=
                        HR_ALARM_THRESHOLD) {
                        alarm_set(ALARM_HEART,
                                  ALARM_SEVERITY_WARNING);
                        ble_alert_send(BLE_ALERT_SPO2_WARN,
                                       &p);
                        LOG_WRN("SpO2 WARNING: %u%%",
                                reading.spo2_pct);
                    } else {
                        LOG_WRN("SpO2 warn reading "
                                "%d/%d: %u%%",
                                spo2_warn_count,
                                HR_ALARM_THRESHOLD,
                                reading.spo2_pct);
                    }
                    break;

                case SPO2_STATUS_NORMAL:
                    spo2_crit_count = 0;
                    spo2_warn_count = 0;
                    break;

                case SPO2_STATUS_NO_SIGNAL:
                    spo2_crit_count = 0;
                    spo2_warn_count = 0;
                    break;
                }

            } else {
                /* No finger — reset all counters */
                low_crit_count  = 0;
                low_warn_count  = 0;
                high_crit_count = 0;
                high_warn_count = 0;
                spo2_crit_count = 0;
                spo2_warn_count = 0;
                LOG_WRN("No finger on HR sensor");
            }
        }
        k_msleep(HR_POLL_MS);
    }
}

/* ══════════════════════════════════════════
 * Fall Detection Thread
 * ══════════════════════════════════════════ */
static void fall_thread_fn(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    LOG_INF("Fall detection thread started");

    #define INACTIVE_ALERT_INTERVAL_MS  30000
    int64_t last_inactive_alert_ms = 0;
    bool    was_inactive           = false;

    while (true) {
        fall_reading_t reading;

        if (fall_detect_read(&reading) == 0) {
            k_mutex_lock(&state_mutex, K_FOREVER);
            sensor_state.fall = reading;
            k_mutex_unlock(&state_mutex);

            /* ── Fall Detection ── */
            if (reading.fall_detected) {
                ble_alert_payload_t p;
                build_ble_payload(&p);
                alarm_set(ALARM_FALL, ALARM_SEVERITY_CRITICAL);
                ble_alert_send(BLE_ALERT_FALL_DETECTED, &p);
                LOG_ERR("FALL DETECTED at %lld ms",
                        reading.fall_timestamp);

                k_msleep(5000);
                fall_detect_reset();
                alarm_clear(ALARM_FALL);

                was_inactive = false;
                last_inactive_alert_ms = 0;
            }

            /* ── Inactive Detection (rate limited) ── */
            if (reading.is_inactive) {
                int64_t now = k_uptime_get();

                bool first_detection = !was_inactive;
                bool interval_elapsed =
                    (now - last_inactive_alert_ms) >=
                    INACTIVE_ALERT_INTERVAL_MS;

                if (first_detection || interval_elapsed) {
                    ble_alert_payload_t p;
                    build_ble_payload(&p);
                    ble_alert_send(BLE_ALERT_WORKER_INACTIVE,
                                   &p);
                    LOG_WRN("Worker inactive for %u sec",
                            reading.inactive_sec);
                    last_inactive_alert_ms = now;
                }

                was_inactive = true;

            } else {
                if (was_inactive) {
                    LOG_INF("Worker active again - "
                            "inactive alerts stopped");
                }
                was_inactive           = false;
                last_inactive_alert_ms = 0;
            }
        }
        k_msleep(FALL_POLL_MS);
    }
}

/* ══════════════════════════════════════════
 * Main Entry Point
 * ══════════════════════════════════════════ */
int main(void)
{
    LOG_INF("========================================");
    LOG_INF("  Worker Safety Monitor Starting Up    ");
    LOG_INF("  Zephyr RTOS on ESP32                 ");
    LOG_INF("========================================");

    int ret = 0;

    /* ── Initialize Alarm ── */
    LOG_INF("Initializing alarm module...");
    ret = alarm_init();
    if (ret < 0) {
        LOG_ERR("Alarm init failed: %d", ret);
        return ret;
    }
    LOG_INF("Alarm module OK");

    /* ── Initialize Gas Sensors ── */
    LOG_INF("Initializing gas sensors...");
    ret = gas_sensor_init();
    if (ret < 0) {
        LOG_WRN("Gas sensor init failed: %d - continuing",
                ret);
    } else {
        LOG_INF("Gas sensors OK");
    }

    /* ── Initialize Heart Rate ── */
    LOG_INF("Initializing heart rate sensor...");
    ret = heart_rate_init();
    if (ret < 0) {
        LOG_WRN("Heart rate init failed: %d - continuing",
                ret);
    } else {
        LOG_INF("Heart rate sensor OK");
    }

    /* ── Initialize Fall Detection ── */
    LOG_INF("Initializing fall detection...");
    ret = fall_detect_init();
    if (ret < 0) {
        LOG_WRN("Fall detect init failed: %d - continuing",
                ret);
    } else {
        LOG_INF("Fall detection OK");
    }

    /* ── Initialize BLE ── */
    LOG_INF("Initializing BLE...");
    ret = ble_alert_init();
    if (ret < 0) {
        LOG_ERR("BLE init failed: %d", ret);
        return ret;
    }
    LOG_INF("BLE OK");

    /* ── Start Monitoring Threads ── */
    LOG_INF("Starting monitoring threads...");

    k_thread_create(&gas_thread, gas_stack, GAS_STACK_SIZE,
                    gas_thread_fn, NULL, NULL, NULL,
                    GAS_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&gas_thread, "gas_monitor");

    k_thread_create(&hr_thread, hr_stack, HR_STACK_SIZE,
                    hr_thread_fn, NULL, NULL, NULL,
                    HR_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&hr_thread, "hr_monitor");

    k_thread_create(&fall_thread, fall_stack, FALL_STACK_SIZE,
                    fall_thread_fn, NULL, NULL, NULL,
                    FALL_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&fall_thread, "fall_monitor");

    LOG_INF("========================================");
    LOG_INF("  All threads started successfully!    ");
    LOG_INF("  System is now monitoring worker      ");
    LOG_INF("========================================");


    /* ── Health Report Loop ── */

    while (true) {
    k_mutex_lock(&state_mutex, K_FOREVER);

    LOG_INF("--- SYSTEM HEALTH REPORT ---");
    LOG_INF("Gas    | H2S:%dmV MQ135:%dmV MQ7:%dmV",
            sensor_state.gas.h2s.raw_mv,
            sensor_state.gas.mq135.raw_mv,
            sensor_state.gas.mq7.raw_mv);
    LOG_INF("Heart  | BPM:%u SpO2:%u%%",
            sensor_state.hr.bpm,
            sensor_state.hr.spo2_pct);
    LOG_INF("Fall   | State:%d Active:%s",
            sensor_state.fall.state,
            sensor_state.fall.is_inactive ? "NO" : "YES");
    LOG_INF("BLE    | Connected:%s Alerts:%u",
            ble_alert_is_connected() ? "YES" : "NO",
            ble_alert_get_count());
    LOG_INF("Alarms | Active:0x%02X", alarm_get_active());
    LOG_INF("----------------------------");

    /* Send live data to GUI every 2 seconds */
    if (ble_alert_is_connected()) {
        ble_alert_payload_t p;
        build_ble_payload(&p);
        ble_alert_send(BLE_ALERT_SYSTEM_OK, &p);
    }

    k_mutex_unlock(&state_mutex);
    k_msleep(2000);   /* Send every 2 seconds */
}

    return 0;
}