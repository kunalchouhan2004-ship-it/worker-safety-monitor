#ifndef GAS_SENSOR_H
#define GAS_SENSOR_H

#include <zephyr/kernel.h>

/* ══════════════════════════════════════════
 * Sensor Warmup Time
 *
 * MQ-series sensors need heating time
 * before readings are accurate.
 * Using longest warmup (H2S = 3 minutes)
 * to ensure all sensors are ready.
 * ══════════════════════════════════════════ */
#define MQ_WARMUP_TIME_MS  180000   /* 3 minutes */

/* ══════════════════════════════════════════
 * H2S Sensor Thresholds (millivolts)
 *
 * Higher voltage = higher gas concentration
 * Thresholds calibrated for MQ-136 sensor
 * ══════════════════════════════════════════ */
#define H2S_WARNING_THRESHOLD_MV    500
#define H2S_DANGER_THRESHOLD_MV     900
#define H2S_CRITICAL_THRESHOLD_MV  3000

/* ══════════════════════════════════════════
 * MQ-135 Air Quality Thresholds (millivolts)
 *
 * Detects: NH3, NOx, benzene, smoke, CO2
 * Higher voltage = worse air quality
 * ══════════════════════════════════════════ */
#define MQ135_WARNING_THRESHOLD_MV  1000
#define MQ135_DANGER_THRESHOLD_MV   2000
#define MQ135_CRITICAL_THRESHOLD_MV 3000

/* ══════════════════════════════════════════
 * MQ-7 Carbon Monoxide Thresholds (millivolts)
 *
 * Detects: CO (carbon monoxide)
 * Higher voltage = higher CO concentration
 * ══════════════════════════════════════════ */
#define MQ7_WARNING_THRESHOLD_MV    900
#define MQ7_DANGER_THRESHOLD_MV    1800
#define MQ7_CRITICAL_THRESHOLD_MV  3000

/* ══════════════════════════════════════════
 * Data Structures
 * ══════════════════════════════════════════ */

typedef enum {
    GAS_LEVEL_SAFE     = 0,
    GAS_LEVEL_WARNING  = 1,
    GAS_LEVEL_DANGER   = 2,
    GAS_LEVEL_CRITICAL = 3,
} gas_level_t;

typedef struct {
    int32_t     raw_mv;
    gas_level_t level;
    bool        is_warning;
    bool        is_dangerous;
    bool        is_critical;
} single_gas_reading_t;

typedef struct {
    single_gas_reading_t h2s;
    single_gas_reading_t mq135;
    single_gas_reading_t mq7;
    bool                 any_warning;
    bool                 any_dangerous;
    bool                 any_critical;
    bool                 warmup_complete;
} gas_reading_t;

/* ══════════════════════════════════════════
 * Function Declarations
 * ══════════════════════════════════════════ */

/**
 * @brief Initialize ADC channels for gas sensors.
 * @return 0 on success, negative errno on failure.
 */
int      gas_sensor_init(void);

/**
 * @brief Read all gas sensors and classify levels.
 * @param out  Pointer to gas_reading_t to store results.
 * @return 0 on success, negative errno on failure.
 */
int      gas_sensor_read(gas_reading_t *out);

/**
 * @brief Check if warmup period has elapsed.
 * @return true if sensors are warmed up.
 */
bool     gas_sensor_is_ready(void);

/**
 * @brief Get remaining warmup time in seconds.
 * @return Seconds remaining, 0 if ready.
 */
uint32_t gas_sensor_warmup_remaining(void);

#endif /* GAS_SENSOR_H */