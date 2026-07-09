#include "fall_detect.h"
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <math.h>

LOG_MODULE_REGISTER(fall_detect, LOG_LEVEL_INF);

/* ── ADXL345 I2C spec from device tree ── */
static struct i2c_dt_spec adxl345_i2c;

/* ── ADXL345 Register Addresses ── */
#define ADXL345_REG_DEVID           0x00
#define ADXL345_REG_THRESH_TAP      0x1D
#define ADXL345_REG_THRESH_FF       0x28
#define ADXL345_REG_TIME_FF         0x29
#define ADXL345_REG_BW_RATE         0x2C
#define ADXL345_REG_POWER_CTL       0x2D
#define ADXL345_REG_INT_ENABLE      0x2E
#define ADXL345_REG_INT_SOURCE      0x30
#define ADXL345_REG_DATA_FORMAT     0x31
#define ADXL345_REG_DATAX0          0x32
#define ADXL345_REG_DATAX1          0x33
#define ADXL345_REG_DATAY0          0x34
#define ADXL345_REG_DATAY1          0x35
#define ADXL345_REG_DATAZ0          0x36
#define ADXL345_REG_DATAZ1          0x37

/* ── ADXL345 Configuration Values ── */
#define ADXL345_DEVID               0xE5   /* Expected device ID    */
#define ADXL345_BW_RATE_100HZ       0x0A   /* 100Hz output rate     */
#define ADXL345_MEASURE_MODE        0x08   /* Enable measurement    */
#define ADXL345_FULL_RES_16G        0x0B   /* Full res, +/-16g      */
#define ADXL345_SCALE_MG            3.9f   /* mg per LSB at full res*/

/* ── Internal state ── */
static bool     initialized       = false;
static bool     in_freefall       = false;
static int64_t  freefall_start_ms = 0;
static int64_t  last_active_ms    = 0;
static fall_state_t current_state = FALL_STATE_NORMAL;

/* ────────────────────────────────────────────
 * Private Helpers
 * ──────────────────────────────────────────── */

/* Write single register */
static int adxl345_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_write_dt(&adxl345_i2c, buf, sizeof(buf));
}

/* Read single register */
static int adxl345_read_reg(uint8_t reg, uint8_t *val)
{
    return i2c_write_read_dt(&adxl345_i2c,
                              &reg, 1,
                              val,  1);
}

/* Read raw XYZ acceleration data */
static int adxl345_read_xyz(int16_t *x,
                              int16_t *y,
                              int16_t *z)
{
    uint8_t buf[6];
    uint8_t reg = ADXL345_REG_DATAX0;

    int ret = i2c_write_read_dt(&adxl345_i2c,
                                 &reg, 1,
                                  buf, 6);
    if (ret < 0) {
        return ret;
    }

    /* Combine low and high bytes */
    *x = (int16_t)((buf[1] << 8) | buf[0]);
    *y = (int16_t)((buf[3] << 8) | buf[2]);
    *z = (int16_t)((buf[5] << 8) | buf[4]);

    return 0;
}

/* Convert raw values to milli-g */
static void raw_to_mg(int16_t      raw_x,
                       int16_t      raw_y,
                       int16_t      raw_z,
                       accel_data_t *out)
{
    out->x_mg = (int32_t)(raw_x * ADXL345_SCALE_MG);
    out->y_mg = (int32_t)(raw_y * ADXL345_SCALE_MG);
    out->z_mg = (int32_t)(raw_z * ADXL345_SCALE_MG);

    /* Calculate total vector magnitude
     * |a| = sqrt(x^2 + y^2 + z^2) */
    float magnitude = sqrtf(
        (float)(out->x_mg * out->x_mg) +
        (float)(out->y_mg * out->y_mg) +
        (float)(out->z_mg * out->z_mg));

    out->total_mg = (int32_t)magnitude;
}

/* Run fall detection state machine */
static void update_fall_state(fall_reading_t *out)
{
    int64_t now_ms   = k_uptime_get();
    int32_t total_mg = out->accel.total_mg;

    switch (current_state) {

    case FALL_STATE_NORMAL:
        /* Check for start of free fall */
        if (total_mg < FALL_FREEFALL_THRESHOLD_MG) {
            current_state     = FALL_STATE_FREEFALL;
            freefall_start_ms = now_ms;
            in_freefall       = true;
            LOG_DBG("Free fall started - total_mg=%d", total_mg);
            break;
        }

        /* Activity detection: deviation from 1g rest */
        {
            int32_t deviation = total_mg - REST_MAGNITUDE_MG;
            if (deviation < 0) {
                deviation = -deviation;
            }

            if (deviation > ACTIVITY_DEVIATION_MG) {
                last_active_ms = now_ms;
                LOG_DBG("Activity detected: total=%d "
                        "deviation=%d mg",
                        total_mg, deviation);
            }
        }

        /* Calculate inactivity duration */
        out->inactive_sec = (uint32_t)
            ((now_ms - last_active_ms) / 1000);

        /* Transition to inactive if still too long */
        if (out->inactive_sec >= INACTIVITY_TIME_SEC) {
            current_state    = FALL_STATE_INACTIVE;
            out->is_inactive = true;
            LOG_WRN("Worker inactive for %u seconds",
                    out->inactive_sec);
        }
        break;

    case FALL_STATE_FREEFALL: {
        int64_t ff_duration = now_ms - freefall_start_ms;

        /* Timeout check first */
        if (ff_duration > FALL_DETECTION_WINDOW_MS) {
            LOG_DBG("Free fall timeout after %lld ms "
                    "- resetting", ff_duration);
            current_state = FALL_STATE_NORMAL;
            in_freefall   = false;
            break;
        }

        /* Still in free fall? */
        if (total_mg < FALL_FREEFALL_THRESHOLD_MG) {
            LOG_DBG("Free fall continuing: %lld ms, "
                    "total=%d mg", ff_duration, total_mg);
            break;
        }

        /* Exited free fall — check for impact */
        if (ff_duration >= FALL_MIN_FREEFALL_MS &&
            total_mg > FALL_IMPACT_THRESHOLD_MG) {
            current_state = FALL_STATE_IMPACT;
            LOG_WRN("Impact detected! total=%d mg "
                    "after %lld ms freefall",
                    total_mg, ff_duration);
        } else if (total_mg > FALL_IMPACT_THRESHOLD_MG) {
            LOG_DBG("Spike but freefall too short "
                    "(%lld ms)", ff_duration);
            current_state = FALL_STATE_NORMAL;
            in_freefall   = false;
        } else {
            LOG_DBG("Normal movement resumed - "
                    "total=%d mg", total_mg);
            current_state = FALL_STATE_NORMAL;
            in_freefall   = false;
        }
        break;
    }

    case FALL_STATE_IMPACT:
        current_state       = FALL_STATE_CONFIRMED;
        out->fall_detected  = true;
        out->fall_timestamp = now_ms;
        LOG_WRN("FALL CONFIRMED at timestamp %lld ms",
                now_ms);
        break;

    case FALL_STATE_CONFIRMED:
        out->fall_detected = true;
        break;

    case FALL_STATE_INACTIVE:
        out->inactive_sec = (uint32_t)
            ((now_ms - last_active_ms) / 1000);
        out->is_inactive  = true;

        /* Return to normal if worker moves */
        {
            int32_t deviation = total_mg - REST_MAGNITUDE_MG;
            if (deviation < 0) {
                deviation = -deviation;
            }

            if (deviation > ACTIVITY_DEVIATION_MG) {
                last_active_ms   = now_ms;
                current_state    = FALL_STATE_NORMAL;
                out->is_inactive = false;
                LOG_INF("Worker active again after "
                        "%u sec (deviation=%d mg)",
                        out->inactive_sec, deviation);
            }
        }
        break;

    default:
        current_state = FALL_STATE_NORMAL;
        break;
    }

    out->state = current_state;
}

/* ────────────────────────────────────────────
 * Public Functions
 * ──────────────────────────────────────────── */

int fall_detect_init(void)
{   
      adxl345_i2c.bus = DEVICE_DT_GET(DT_NODELABEL(i2c0));
      adxl345_i2c.addr = 0x1D
;

    /* Check I2C bus is ready */
    if (!i2c_is_ready_dt(&adxl345_i2c)) {
        LOG_ERR("ADXL345 I2C bus not ready");
        return -ENODEV;
    }

    /* Verify device ID */
    uint8_t dev_id = 0;
    int ret = adxl345_read_reg(ADXL345_REG_DEVID, &dev_id);
    if (ret < 0) {
        LOG_ERR("Failed to read ADXL345 device ID: %d", ret);
        return ret;
    }

    if (dev_id != ADXL345_DEVID) {
        LOG_ERR("Wrong device ID: 0x%02X (expected 0x%02X)",
                dev_id, ADXL345_DEVID);
        return -ENODEV;
    }

    LOG_INF("ADXL345 found - Device ID: 0x%02X", dev_id);

    /* Set output data rate to 100Hz */
    ret = adxl345_write_reg(ADXL345_REG_BW_RATE,
                             ADXL345_BW_RATE_100HZ);
    if (ret < 0) {
        LOG_ERR("BW rate config failed: %d", ret);
        return ret;
    }

    /* Set full resolution +/-16g range */
    ret = adxl345_write_reg(ADXL345_REG_DATA_FORMAT,
                             ADXL345_FULL_RES_16G);
    if (ret < 0) {
        LOG_ERR("Data format config failed: %d", ret);
        return ret;
    }

    /* Enable measurement mode */
    ret = adxl345_write_reg(ADXL345_REG_POWER_CTL,
                             ADXL345_MEASURE_MODE);
    if (ret < 0) {
        LOG_ERR("Power control config failed: %d", ret);
        return ret;
    }

    /* Initialize activity tracking */
    last_active_ms = k_uptime_get();
    initialized    = true;

    LOG_INF("ADXL345 initialized successfully");
    LOG_INF("Fall detection active");
    LOG_INF("Free fall threshold : %d mg",
            FALL_FREEFALL_THRESHOLD_MG);
    LOG_INF("Impact threshold    : %d mg",
            FALL_IMPACT_THRESHOLD_MG);

    return 0;
}

bool fall_detect_is_connected(void)
{
    if (!i2c_is_ready_dt(&adxl345_i2c)) {
        return false;
    }

    uint8_t dev_id = 0;
    int ret = adxl345_read_reg(ADXL345_REG_DEVID, &dev_id);
    return (ret == 0 && dev_id == ADXL345_DEVID);
}

int fall_detect_read(fall_reading_t *out)
{
    if (!initialized) {
        return -EINVAL;   /* Silent - no sensor connected */
    }

    /* Reset output flags */
    out->fall_detected = false;
    out->is_inactive   = false;

    /* Read raw XYZ data */
    int16_t raw_x, raw_y, raw_z;
    int ret = adxl345_read_xyz(&raw_x, &raw_y, &raw_z);
    if (ret < 0) {
        LOG_ERR("Failed to read ADXL345 data: %d", ret);
        return ret;
    }

    /* Convert to milli-g */
    raw_to_mg(raw_x, raw_y, raw_z, &out->accel);

    LOG_DBG("Accel X:%d Y:%d Z:%d Total:%d mg",
            out->accel.x_mg,
            out->accel.y_mg,
            out->accel.z_mg,
            out->accel.total_mg);

    /* Run fall detection state machine */
    update_fall_state(out);

    return 0;
}

void fall_detect_reset(void)
{
    current_state     = FALL_STATE_NORMAL;
    in_freefall       = false;
    freefall_start_ms = 0;
    last_active_ms    = k_uptime_get();
    LOG_INF("Fall detection state reset");
}