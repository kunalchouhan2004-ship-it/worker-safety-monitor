#ifndef HEART_RATE_H
#define HEART_RATE_H

#include <zephyr/kernel.h>

/* ══════════════════════════════════════════
 * Heart Rate Thresholds (BPM)
 * Normal adult range: 60-100 BPM
 * ══════════════════════════════════════════ */
#define HR_LOW_WARNING_BPM       50    /* Below normal - warning    */
#define HR_LOW_CRITICAL_BPM      40    /* Critically low - danger   */
#define HR_HIGH_WARNING_BPM     110    /* Above normal - warning    */
#define HR_HIGH_CRITICAL_BPM    130    /* Critically high - danger  */

/* ══════════════════════════════════════════
 * SpO2 Thresholds (%)
 * Normal SpO2: 95-100%
 * ══════════════════════════════════════════ */
#define SPO2_LOW_WARNING_PCT      94    /* Below normal - warning   */
#define SPO2_LOW_CRITICAL_PCT     90    /* Critically low - danger  */

/* ══════════════════════════════════════════
 * Sensor Settings
 * ══════════════════════════════════════════ */
#define HR_SAMPLE_WINDOW_MS     4000   /* Measure over 4 seconds   */
#define HR_NO_FINGER_THRESHOLD   50000   /* Below this = no finger   */

/* ══════════════════════════════════════════
 * Data Structures
 * ══════════════════════════════════════════ */

/* Heart rate status */
typedef enum {
    HR_STATUS_NORMAL   = 0,   /* BPM within safe range     */
    HR_STATUS_LOW_WARN = 1,   /* BPM slightly low          */
    HR_STATUS_LOW_CRIT = 2,   /* BPM critically low        */
    HR_STATUS_HIGH_WARN= 3,   /* BPM slightly high         */
    HR_STATUS_HIGH_CRIT= 4,   /* BPM critically high       */
    HR_STATUS_NO_SIGNAL= 5,   /* No finger detected        */
} hr_status_t;

/* SpO2 status */
typedef enum {
    SPO2_STATUS_NORMAL   = 0,  /* SpO2 within safe range   */
    SPO2_STATUS_LOW_WARN = 1,  /* SpO2 slightly low        */
    SPO2_STATUS_LOW_CRIT = 2,  /* SpO2 critically low      */
    SPO2_STATUS_NO_SIGNAL= 3,  /* No finger detected       */
} spo2_status_t;

/* Combined MAX30102 reading */
typedef struct {
    uint16_t     bpm;           /* Heart rate in BPM         */
    uint8_t      spo2_pct;      /* Blood oxygen percentage   */
    bool         finger_detected; /* true if finger on sensor */
    bool         is_abnormal;   /* true if BPM out of range  */
    hr_status_t  hr_status;     /* Detailed HR status        */
    spo2_status_t spo2_status;  /* Detailed SpO2 status      */
} hr_reading_t;

/* ══════════════════════════════════════════
 * Function Declarations
 * ══════════════════════════════════════════ */

/**
 * @brief Initialize the MAX30102 sensor over I2C.
 * @return 0 on success, negative errno on failure.
 */
int heart_rate_init(void);

/**
 * @brief Read heart rate and SpO2 from MAX30102.
 *        This function blocks for HR_SAMPLE_WINDOW_MS.
 * @param out  Pointer to hr_reading_t to store results.
 * @return 0 on success, negative errno on failure.
 */
int heart_rate_read(hr_reading_t *out);

/**
 * @brief Check if MAX30102 sensor is connected and responding.
 * @return true if connected, false otherwise.
 */
bool heart_rate_is_connected(void);

#endif /* HEART_RATE_H */