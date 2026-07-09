#ifndef FALL_DETECT_H
#define FALL_DETECT_H

#include <zephyr/kernel.h>

/* ══════════════════════════════════════════
 * Fall Detection Thresholds
 * ══════════════════════════════════════════ */
#define FALL_FREEFALL_THRESHOLD_MG    400
#define FALL_IMPACT_THRESHOLD_MG     2500
#define FALL_DETECTION_WINDOW_MS      500
#define FALL_MIN_FREEFALL_MS           50

/* ══════════════════════════════════════════
 * Activity Detection (deviation-based)
 *
 * At rest: total ≈ 1000mg (gravity)
 * Active: |total - 1000| > 200mg
 * ══════════════════════════════════════════ */
#define REST_MAGNITUDE_MG            1000
#define ACTIVITY_DEVIATION_MG         200
#define INACTIVITY_TIME_SEC            10

/* ══════════════════════════════════════════
 * Data Structures
 * ══════════════════════════════════════════ */

typedef struct {
    int32_t x_mg;
    int32_t y_mg;
    int32_t z_mg;
    int32_t total_mg;
} accel_data_t;

typedef enum {
    FALL_STATE_NORMAL    = 0,
    FALL_STATE_FREEFALL  = 1,
    FALL_STATE_IMPACT    = 2,
    FALL_STATE_CONFIRMED = 3,
    FALL_STATE_INACTIVE  = 4,
} fall_state_t;

typedef struct {
    accel_data_t  accel;
    fall_state_t  state;
    bool          fall_detected;
    bool          is_inactive;
    int64_t       fall_timestamp;
    uint32_t      inactive_sec;
} fall_reading_t;

/* ══════════════════════════════════════════
 * Function Declarations
 * ══════════════════════════════════════════ */

int  fall_detect_init(void);
int  fall_detect_read(fall_reading_t *out);
void fall_detect_reset(void);
bool fall_detect_is_connected(void);

#endif /* FALL_DETECT_H */