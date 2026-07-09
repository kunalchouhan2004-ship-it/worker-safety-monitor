#ifndef BLE_ALERT_H
#define BLE_ALERT_H

#include <zephyr/kernel.h>

#define BLE_DEVICE_NAME       "WorkerSafety"
#define BLE_ALERT_QUEUE_SIZE   10

typedef enum {
    /* System */
    BLE_ALERT_SYSTEM_OK       = 0x00,
    BLE_ALERT_SYSTEM_STARTUP  = 0x01,

    /* Gas Sensors */
    BLE_ALERT_H2S_WARNING     = 0x10,
    BLE_ALERT_H2S_DANGER      = 0x11,
    BLE_ALERT_H2S_CRITICAL    = 0x12,
    BLE_ALERT_MQ135_WARNING   = 0x13,
    BLE_ALERT_MQ135_DANGER    = 0x14,
    BLE_ALERT_MQ135_CRITICAL  = 0x15,   /* NEW */
    BLE_ALERT_MQ7_WARNING     = 0x16,   /* Renumbered */
    BLE_ALERT_MQ7_DANGER      = 0x17,   /* Renumbered */
    BLE_ALERT_MQ7_CRITICAL    = 0x18,   /* NEW */

    /* Heart Rate */
    BLE_ALERT_HR_LOW_WARNING  = 0x20,
    BLE_ALERT_HR_LOW_CRITICAL = 0x21,
    BLE_ALERT_HR_HIGH_WARNING = 0x22,
    BLE_ALERT_HR_HIGH_CRITICAL= 0x23,
    BLE_ALERT_HR_NO_SIGNAL    = 0x24,
    BLE_ALERT_SPO2_LOW        = 0x25,
    BLE_ALERT_SPO2_WARN       = 0x26,   /* NEW */

    /* Fall Detection */
    BLE_ALERT_FALL_DETECTED   = 0x30,
    BLE_ALERT_WORKER_INACTIVE = 0x31,
} ble_alert_type_t;

typedef struct __packed {
    uint8_t  alert_type;
    uint8_t  hr_bpm;
    uint8_t  spo2_pct;
    int16_t  h2s_mv;
    int16_t  mq135_mv;
    int16_t  mq7_mv;
} ble_alert_payload_t;

int      ble_alert_init(void);
void     ble_alert_send(ble_alert_type_t type,
                        const ble_alert_payload_t *payload);
bool     ble_alert_is_connected(void);
uint32_t ble_alert_get_count(void);

#endif /* BLE_ALERT_H */