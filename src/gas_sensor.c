#include "gas_sensor.h"
#include <zephyr/drivers/adc.h>
#include <zephyr/logging/log.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>

LOG_MODULE_REGISTER(gas_sensor, LOG_LEVEL_INF);

static const struct device *adc_dev;

static const struct adc_channel_cfg ch_h2s = {
    .gain             = ADC_GAIN_1,
    .reference        = ADC_REF_INTERNAL,
    .acquisition_time = ADC_ACQ_TIME_DEFAULT,
    .channel_id       = 4,
};
static const struct adc_channel_cfg ch_mq135 = {
    .gain             = ADC_GAIN_1,
    .reference        = ADC_REF_INTERNAL,
    .acquisition_time = ADC_ACQ_TIME_DEFAULT,
    .channel_id       = 5,
};
static const struct adc_channel_cfg ch_mq7 = {
    .gain             = ADC_GAIN_1,
    .reference        = ADC_REF_INTERNAL,
    .acquisition_time = ADC_ACQ_TIME_DEFAULT,
    .channel_id       = 6,
};

static int16_t h2s_buf;
static int16_t mq135_buf;
static int16_t mq7_buf;

static int64_t init_time_ms = 0;
static bool    initialized  = false;

#define ADC_RESOLUTION  12
#define ADC_VREF_MV   1100

static int read_channel_mv(uint8_t channel_id,
                            int16_t *buf,
                            int32_t *mv_out)
{
    struct adc_sequence seq = {
        .channels    = BIT(channel_id),
        .buffer      = buf,
        .buffer_size = sizeof(*buf),
        .resolution  = ADC_RESOLUTION,
    };

    int ret = adc_read(adc_dev, &seq);
    if (ret < 0) {
        LOG_ERR("ADC read ch%d failed: %d", channel_id, ret);
        return ret;
    }

    /*
     * Use Zephyr's calibrated conversion
     *
     * adc_raw_to_millivolts() uses:
     *   - The specified VREF
     *   - The specified gain
     *   - The specified resolution
     *   - Proper division (not bit shift)
     *
     * It modifies the value in-place
     */
    int32_t val_mv = (int32_t)*buf;
    ret = adc_raw_to_millivolts(ADC_VREF_MV,
                                 ADC_GAIN_1,
                                 ADC_RESOLUTION,
                                 &val_mv);
    if (ret < 0) {
        /* Fallback: manual calculation if helper fails */
        val_mv = ((int32_t)(*buf) * ADC_VREF_MV) /
                 ((1 << ADC_RESOLUTION) - 1);
        LOG_WRN("adc_raw_to_millivolts failed on ch%d, "
                "using manual calc: %d mV",
                channel_id, val_mv);
    }

    /* Clamp to valid range */
    if (val_mv < 0) {
        val_mv = 0;
    }

    *mv_out = val_mv;
    return 0;
}

static void classify(single_gas_reading_t *out,
                      int32_t mv,
                      int32_t warn_mv,
                      int32_t danger_mv,
                      int32_t crit_mv)
{
    out->raw_mv       = mv;
    out->is_warning   = (mv >= warn_mv);
    out->is_dangerous = (mv >= danger_mv);
    out->is_critical  = (mv >= crit_mv);

    if (out->is_critical)       out->level = GAS_LEVEL_CRITICAL;
    else if (out->is_dangerous) out->level = GAS_LEVEL_DANGER;
    else if (out->is_warning)   out->level = GAS_LEVEL_WARNING;
    else                        out->level = GAS_LEVEL_SAFE;
}

int gas_sensor_init(void)
{
    adc_dev = DEVICE_DT_GET(DT_NODELABEL(adc1));
    if (!device_is_ready(adc_dev)) {
        LOG_ERR("ADC1 device not ready");
        return -ENODEV;
    }

    int ret;
    ret = adc_channel_setup(adc_dev, &ch_h2s);
    if (ret < 0) {
        LOG_ERR("H2S channel setup failed: %d", ret);
        return ret;
    }

    ret = adc_channel_setup(adc_dev, &ch_mq135);
    if (ret < 0) {
        LOG_ERR("MQ135 channel setup failed: %d", ret);
        return ret;
    }

    ret = adc_channel_setup(adc_dev, &ch_mq7);
    if (ret < 0) {
        LOG_ERR("MQ7 channel setup failed: %d", ret);
        return ret;
    }

    init_time_ms = k_uptime_get();
    initialized  = true;

    LOG_INF("Gas sensors initialized");
    LOG_INF("ADC VREF: %d mV, Resolution: %d bits",
            ADC_VREF_MV, ADC_RESOLUTION);
    LOG_INF("Warming up - please wait %d seconds",
            MQ_WARMUP_TIME_MS / 1000);
    return 0;
}

bool gas_sensor_is_ready(void)
{
    if (!initialized) return false;
    return ((k_uptime_get() - init_time_ms) >= MQ_WARMUP_TIME_MS);
}

uint32_t gas_sensor_warmup_remaining(void)
{
    if (!initialized || gas_sensor_is_ready()) return 0;
    int64_t elapsed = k_uptime_get() - init_time_ms;
    return (uint32_t)((MQ_WARMUP_TIME_MS - elapsed) / 1000);
}

int gas_sensor_read(gas_reading_t *out)
{
    if (!initialized) {
        LOG_ERR("Gas sensors not initialized");
        return -EINVAL;
    }

    out->warmup_complete = gas_sensor_is_ready();
    if (!out->warmup_complete) {
        LOG_WRN("Sensors warming up - %u seconds remaining",
                gas_sensor_warmup_remaining());
    }

    int32_t mv;
    int ret;

    ret = read_channel_mv(4, &h2s_buf, &mv);
    if (ret < 0) return ret;
    classify(&out->h2s, mv,
             H2S_WARNING_THRESHOLD_MV,
             H2S_DANGER_THRESHOLD_MV,
             H2S_CRITICAL_THRESHOLD_MV);

    ret = read_channel_mv(5, &mq135_buf, &mv);
    if (ret < 0) return ret;
    classify(&out->mq135, mv,
             MQ135_WARNING_THRESHOLD_MV,
             MQ135_DANGER_THRESHOLD_MV,
             MQ135_CRITICAL_THRESHOLD_MV);

    ret = read_channel_mv(6, &mq7_buf, &mv);
    if (ret < 0) return ret;
    classify(&out->mq7, mv,
             MQ7_WARNING_THRESHOLD_MV,
             MQ7_DANGER_THRESHOLD_MV,
             MQ7_CRITICAL_THRESHOLD_MV);

    out->any_warning   = out->h2s.is_warning   ||
                         out->mq135.is_warning  ||
                         out->mq7.is_warning;
    out->any_dangerous = out->h2s.is_dangerous  ||
                         out->mq135.is_dangerous ||
                         out->mq7.is_dangerous;
    out->any_critical  = out->h2s.is_critical   ||
                         out->mq135.is_critical  ||
                         out->mq7.is_critical;

    LOG_DBG("H2S:%dmV MQ135:%dmV MQ7:%dmV",
            out->h2s.raw_mv,
            out->mq135.raw_mv,
            out->mq7.raw_mv);
    return 0;
}