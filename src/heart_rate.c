#include "heart_rate.h"
#include <zephyr/drivers/sensor.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(heart_rate, LOG_LEVEL_INF);

/* ── MAX30102 Register Addresses ── */
#define MAX30102_REG_INT_STATUS1    0x00
#define MAX30102_REG_FIFO_WR_PTR    0x04
#define MAX30102_REG_FIFO_RD_PTR    0x06
#define MAX30102_REG_FIFO_DATA      0x07
#define MAX30102_REG_FIFO_CONFIG    0x08
#define MAX30102_REG_MODE_CONFIG    0x09
#define MAX30102_REG_SPO2_CONFIG    0x0A
#define MAX30102_REG_LED1_PA        0x0C
#define MAX30102_REG_LED2_PA        0x0D
#define MAX30102_REG_PART_ID        0xFF

/* ── MAX30102 Configuration Values ── */
#define MAX30102_MODE_HR_SPO2       0x03
#define MAX30102_FIFO_ROLLOVER_EN   0x10
#define MAX30102_SPO2_ADC_RGE       0x20
#define MAX30102_SPO2_SR            0x04
#define MAX30102_LED_PW             0x03
#define MAX30102_LED_CURRENT        0x1F
#define MAX30102_PART_ID_VAL        0x15

/* ── I2C spec for MAX30102 ── */
static struct i2c_dt_spec max30102_i2c;

/* ── Internal state ── */
static bool initialized = false;

/* ── Sample buffer for FIFO readings ── */
#define FIFO_SAMPLE_COUNT    400
static uint32_t red_buf[FIFO_SAMPLE_COUNT];
static uint32_t ir_buf[FIFO_SAMPLE_COUNT];

/* ────────────────────────────────────────────
 * Private Helpers
 * ──────────────────────────────────────────── */

static int max30102_write_reg(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_write_dt(&max30102_i2c, buf, sizeof(buf));
}

static int max30102_read_reg(uint8_t reg, uint8_t *val)
{
    return i2c_write_read_dt(&max30102_i2c,
                              &reg, 1,
                              val,  1);
}

static int max30102_read_bytes(uint8_t reg,
                                uint8_t *buf,
                                uint8_t  len)
{
    return i2c_write_read_dt(&max30102_i2c,
                              &reg, 1,
                              buf,  len);
}

static bool is_finger_detected(uint32_t ir_value)
{
    return (ir_value > HR_NO_FINGER_THRESHOLD);
}

static uint16_t calculate_bpm(uint32_t *ir_data, int count)
{
    int      peak_count = 0;
    uint32_t prev_val   = 0;
    uint32_t threshold  = 0;
    uint32_t max_val    = 0;
    uint32_t min_val    = UINT32_MAX;
    uint64_t sum        = 0;

    /* Find min, max and mean */
    for (int i = 0; i < count; i++) {
        if (ir_data[i] > max_val) max_val = ir_data[i];
        if (ir_data[i] < min_val) min_val = ir_data[i];
        sum += ir_data[i];
    }
    uint32_t mean_val = (uint32_t)(sum / count);
    uint32_t ac_range = max_val - min_val;

    /* Threshold = mean + 30% of AC swing */
    threshold = mean_val - (ac_range * 30 / 100);

    /* Guard: if AC range too small, no finger or no signal */
    if (ac_range < 200) {
        LOG_WRN("AC range too small: %u - weak signal", ac_range);
        return 0;
    }

    /* Count rising edge crossings of threshold */
    prev_val = ir_data[0];
    for (int i = 1; i < count; i++) {
        if (ir_data[i] < threshold &&
            prev_val >= threshold) {
            peak_count++;
        }
        prev_val = ir_data[i];
    }

    LOG_INF("AC range: %u  Threshold: %u  Peaks: %d",
            ac_range, threshold, peak_count);

    if (count == 0 || peak_count == 0) return 0;

    return (uint16_t)((peak_count * 6000) / count);
}

static uint8_t calculate_spo2(uint32_t *red_data,
                                uint32_t *ir_data,
                                int       count)
{
    if (count == 0) return 0;

    uint64_t red_sum = 0, ir_sum = 0;
    uint32_t red_max = 0, red_min = UINT32_MAX;
    uint32_t ir_max  = 0, ir_min  = UINT32_MAX;

    for (int i = 0; i < count; i++) {
        red_sum += red_data[i];
        ir_sum  += ir_data[i];
        if (red_data[i] > red_max) red_max = red_data[i];
        if (red_data[i] < red_min) red_min = red_data[i];
        if (ir_data[i]  > ir_max)  ir_max  = ir_data[i];
        if (ir_data[i]  < ir_min)  ir_min  = ir_data[i];
    }

    uint32_t red_dc = (uint32_t)(red_sum / count);
    uint32_t ir_dc  = (uint32_t)(ir_sum  / count);
    uint32_t red_ac = red_max - red_min;
    uint32_t ir_ac  = ir_max  - ir_min;

    if (ir_ac < 200 || ir_dc == 0 || red_dc == 0) return 0;

    uint32_t ir_ratio  = (ir_ac  * 1000) / ir_dc;
    if (ir_ratio == 0) return 0;

    uint32_t red_ratio = (red_ac * 1000) / red_dc;
    uint32_t R         = (red_ratio * 100) / ir_ratio;

    int32_t spo2 = 110 - (int32_t)(25 * R / 100);

    if (spo2 > 100) spo2 = 100;
    if (spo2 < 80)  spo2 = 0;

    return (uint8_t)spo2;
}

static hr_status_t get_hr_status(uint16_t bpm,
                                  bool     finger)
{
    if (!finger)              return HR_STATUS_NO_SIGNAL;
    if (bpm < HR_LOW_CRITICAL_BPM)  return HR_STATUS_LOW_CRIT;
    if (bpm < HR_LOW_WARNING_BPM)   return HR_STATUS_LOW_WARN;
    if (bpm > HR_HIGH_CRITICAL_BPM) return HR_STATUS_HIGH_CRIT;
    if (bpm > HR_HIGH_WARNING_BPM)  return HR_STATUS_HIGH_WARN;
    return HR_STATUS_NORMAL;
}

static spo2_status_t get_spo2_status(uint8_t spo2,
                                      bool    finger)
{
    if (!finger)                      return SPO2_STATUS_NO_SIGNAL;
    if (spo2 < SPO2_LOW_CRITICAL_PCT) return SPO2_STATUS_LOW_CRIT;
    if (spo2 < SPO2_LOW_WARNING_PCT)  return SPO2_STATUS_LOW_WARN;
    return SPO2_STATUS_NORMAL;
}

/* ────────────────────────────────────────────
 * Public Functions
 * ──────────────────────────────────────────── */

int heart_rate_init(void)
{  
     max30102_i2c.bus = DEVICE_DT_GET(DT_NODELABEL(i2c0));
     max30102_i2c.addr = 0x57;

    if (!i2c_is_ready_dt(&max30102_i2c)) {
        LOG_ERR("MAX30102 I2C bus not ready");
        return -ENODEV;
    }

    uint8_t part_id = 0;
    int ret = max30102_read_reg(MAX30102_REG_PART_ID,
                                 &part_id);
    if (ret < 0) {
        LOG_ERR("Failed to read MAX30102 part ID: %d", ret);
        return ret;
    }

    if (part_id != MAX30102_PART_ID_VAL) {
        LOG_ERR("Wrong part ID: 0x%02X (expected 0x%02X)",
                part_id, MAX30102_PART_ID_VAL);
        return -ENODEV;
    }

    LOG_INF("MAX30102 found - Part ID: 0x%02X", part_id);

    ret = max30102_write_reg(MAX30102_REG_MODE_CONFIG, 0x40);
    if (ret < 0) {
        LOG_ERR("MAX30102 reset failed: %d", ret);
        return ret;
    }
    k_msleep(100);

    ret = max30102_write_reg(MAX30102_REG_FIFO_CONFIG,
                              MAX30102_FIFO_ROLLOVER_EN);
    if (ret < 0) {
        LOG_ERR("FIFO config failed: %d", ret);
        return ret;
    }

    ret = max30102_write_reg(MAX30102_REG_SPO2_CONFIG,
                              MAX30102_SPO2_ADC_RGE |
                              MAX30102_SPO2_SR      |
                              MAX30102_LED_PW);
    if (ret < 0) {
        LOG_ERR("SpO2 config failed: %d", ret);
        return ret;
    }

    max30102_write_reg(MAX30102_REG_LED1_PA,
                       MAX30102_LED_CURRENT);
    max30102_write_reg(MAX30102_REG_LED2_PA,
                       MAX30102_LED_CURRENT);

    ret = max30102_write_reg(MAX30102_REG_MODE_CONFIG,
                              MAX30102_MODE_HR_SPO2);
    if (ret < 0) {
        LOG_ERR("Mode config failed: %d", ret);
        return ret;
    }

    initialized = true;
    LOG_INF("MAX30102 initialized successfully");
    LOG_INF("Measuring HR and SpO2 - place finger on sensor");
    return 0;
}

bool heart_rate_is_connected(void)
{
    if (!i2c_is_ready_dt(&max30102_i2c)) {
        return false;
    }

    uint8_t part_id = 0;
    int ret = max30102_read_reg(MAX30102_REG_PART_ID,
                                 &part_id);
    return (ret == 0 && part_id == MAX30102_PART_ID_VAL);
}

#define BPM_HISTORY_SIZE  3
static uint16_t bpm_history[BPM_HISTORY_SIZE] = {0};
static uint8_t  bpm_history_idx = 0;

static uint16_t smooth_bpm(uint16_t new_bpm)
{
    if (new_bpm == 0) return 0;

    bpm_history[bpm_history_idx] = new_bpm;
    bpm_history_idx = (bpm_history_idx + 1) % BPM_HISTORY_SIZE;

    uint32_t sum   = 0;
    uint8_t  count = 0;
    for (int i = 0; i < BPM_HISTORY_SIZE; i++) {
        if (bpm_history[i] > 0) {
            sum += bpm_history[i];
            count++;
        }
    }
    return (count > 0) ? (uint16_t)(sum / count) : 0;
}

int heart_rate_read(hr_reading_t *out)
{
    if (!initialized) {
        return -EINVAL;
    }

    out->bpm             = 0;
    out->spo2_pct        = 0;
    out->finger_detected = false;
    out->is_abnormal     = false;

    uint8_t raw[6];
    int ret = max30102_read_bytes(MAX30102_REG_FIFO_DATA, raw, 6);
    if (ret < 0) {
        LOG_ERR("FIFO read failed: %d", ret);
        return ret;
    }

    uint32_t ir_check = ((uint32_t)(raw[3] & 0x03) << 16) |
                        ((uint32_t)raw[4] << 8)            |
                         (uint32_t)raw[5];

    if (!is_finger_detected(ir_check)) {
        LOG_WRN("No finger detected on MAX30102");
        out->hr_status   = HR_STATUS_NO_SIGNAL;
        out->spo2_status = SPO2_STATUS_NO_SIGNAL;
        return 0;
    }

    uint8_t wr_ptr = 0;
    max30102_read_reg(MAX30102_REG_FIFO_WR_PTR, &wr_ptr);
    max30102_write_reg(MAX30102_REG_FIFO_RD_PTR, wr_ptr);
    k_msleep(1000);

    int sample_count = 0;
    int64_t start = k_uptime_get();

    while ((k_uptime_get() - start) < HR_SAMPLE_WINDOW_MS &&
            sample_count < FIFO_SAMPLE_COUNT) {

        uint8_t rd_ptr = 0;
        max30102_read_reg(MAX30102_REG_FIFO_WR_PTR, &wr_ptr);
        max30102_read_reg(MAX30102_REG_FIFO_RD_PTR, &rd_ptr);

        int num_samples = ((int)wr_ptr - (int)rd_ptr + 32) % 32;

        if (num_samples == 0) {
            k_msleep(10);
            continue;
        }

        for (int s = 0; s < num_samples &&
             sample_count < FIFO_SAMPLE_COUNT; s++) {

            ret = max30102_read_bytes(MAX30102_REG_FIFO_DATA,
                                       raw, 6);
            if (ret < 0) {
                LOG_ERR("FIFO read failed: %d", ret);
                return ret;
            }

            red_buf[sample_count] =
                ((uint32_t)(raw[0] & 0x03) << 16) |
                ((uint32_t)raw[1] << 8) |
                 (uint32_t)raw[2];

            ir_buf[sample_count] =
                ((uint32_t)(raw[3] & 0x03) << 16) |
                ((uint32_t)raw[4] << 8) |
                 (uint32_t)raw[5];

            sample_count++;
        }

        k_msleep(10);
    }

    LOG_INF("Samples collected: %d", sample_count);

    if (sample_count == 0) {
        LOG_WRN("No samples collected from MAX30102");
        out->hr_status   = HR_STATUS_NO_SIGNAL;
        out->spo2_status = SPO2_STATUS_NO_SIGNAL;
        return 0;
    }

    out->finger_detected = is_finger_detected(
                               ir_buf[sample_count - 1]);

    if (!out->finger_detected) {
        LOG_WRN("No finger detected on MAX30102");
        out->hr_status   = HR_STATUS_NO_SIGNAL;
        out->spo2_status = SPO2_STATUS_NO_SIGNAL;
        return 0;
    }

    out->bpm = smooth_bpm(calculate_bpm(ir_buf, sample_count));
    out->spo2_pct = calculate_spo2(red_buf, ir_buf, sample_count);

    out->hr_status   = get_hr_status(out->bpm,
                                      out->finger_detected);
    out->spo2_status = get_spo2_status(out->spo2_pct,
                                        out->finger_detected);

    out->is_abnormal = (out->hr_status != HR_STATUS_NORMAL) ||
                       (out->spo2_status != SPO2_STATUS_NORMAL);

    LOG_INF("HR: %u BPM | SpO2: %u%% | Status: %d",
            out->bpm,
            out->spo2_pct,
            out->hr_status);

    return 0;
}