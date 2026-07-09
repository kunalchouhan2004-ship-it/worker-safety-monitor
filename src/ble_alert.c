#include "ble_alert.h"
#include <stdio.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/logging/log.h>
#include <string.h>

LOG_MODULE_REGISTER(ble_alert, LOG_LEVEL_INF);

#define BT_UUID_SAFETY_SERVICE_VAL \
    BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef0)

#define BT_UUID_ALERT_CHAR_VAL \
    BT_UUID_128_ENCODE(0x12345678, 0x1234, 0x5678, 0x1234, 0x56789abcdef1)

static struct bt_uuid_128 safety_service_uuid =
    BT_UUID_INIT_128(BT_UUID_SAFETY_SERVICE_VAL);
static struct bt_uuid_128 alert_char_uuid =
    BT_UUID_INIT_128(BT_UUID_ALERT_CHAR_VAL);

static struct bt_conn   *current_conn   = NULL;
static bool              notify_enabled = false;
static uint32_t          alert_count    = 0;
static ble_alert_payload_t current_payload;

static char last_alert_text[60] = "STARTUP|H2S:0|MQ:0|CO:0|HR:0|SPO2:0";

static ssize_t alert_read_cb(struct bt_conn *conn,
                              const struct bt_gatt_attr *attr,
                              void *buf, uint16_t len, uint16_t offset)
{
    return bt_gatt_attr_read(conn, attr, buf, len, offset,
                             last_alert_text, strlen(last_alert_text));
}

static void alert_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
    notify_enabled = (value == BT_GATT_CCC_NOTIFY);
    LOG_INF("BLE notifications %s", notify_enabled ? "enabled" : "disabled");
}

BT_GATT_SERVICE_DEFINE(safety_svc,
    BT_GATT_PRIMARY_SERVICE(&safety_service_uuid),
    BT_GATT_CHARACTERISTIC(&alert_char_uuid.uuid,
        BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
        BT_GATT_PERM_READ,
        alert_read_cb, NULL, &current_payload),
    BT_GATT_CCC(alert_ccc_changed,
        BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),
);

static const struct bt_data ad[] = {
    BT_DATA_BYTES(BT_DATA_FLAGS, BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR),
    BT_DATA(BT_DATA_NAME_COMPLETE, BLE_DEVICE_NAME,
            sizeof(BLE_DEVICE_NAME) - 1),
};

static void on_connected(struct bt_conn *conn, uint8_t err)
{
    if (err) {
        LOG_ERR("BLE connection failed (err %u)", err);
        return;
    }
    current_conn = bt_conn_ref(conn);
    LOG_INF("BLE device connected!");
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason)
{
    LOG_INF("BLE device disconnected (reason %u)", reason);
    if (current_conn) {
        bt_conn_unref(current_conn);
        current_conn   = NULL;
        notify_enabled = false;
    }
    int ret = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1,
                               ad, ARRAY_SIZE(ad), NULL, 0);
    if (ret < 0) {
        LOG_ERR("Failed to restart advertising: %d", ret);
    } else {
        LOG_INF("Advertising restarted");
    }
}

BT_CONN_CB_DEFINE(conn_callbacks) = {
    .connected    = on_connected,
    .disconnected = on_disconnected,
};

int ble_alert_init(void)
{
    int ret = bt_enable(NULL);
    if (ret < 0) {
        LOG_ERR("BLE enable failed: %d", ret);
        return ret;
    }
    LOG_INF("BLE stack initialized");

    ret = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1,
                           ad, ARRAY_SIZE(ad), NULL, 0);
    if (ret < 0) {
        LOG_ERR("BLE advertising start failed: %d", ret);
        return ret;
    }

    ble_alert_payload_t startup = { .alert_type = BLE_ALERT_SYSTEM_STARTUP };
    memcpy(&current_payload, &startup, sizeof(startup));

    LOG_INF("BLE advertising started");
    LOG_INF("Device name : \"%s\"", BLE_DEVICE_NAME);
    LOG_INF("Scan with nRF Connect app on your phone");
    return 0;
}

void ble_alert_send(ble_alert_type_t type,
                    const ble_alert_payload_t *payload)
{
    char text[60];
    const char *alert_str;

    switch (type) {
    case BLE_ALERT_SYSTEM_OK:       alert_str = "OK";       break;
    case BLE_ALERT_SYSTEM_STARTUP:  alert_str = "STARTUP";  break;
    case BLE_ALERT_H2S_WARNING:     alert_str = "H2S_WARN"; break;
    case BLE_ALERT_H2S_DANGER:      alert_str = "H2S_DNGR"; break;
    case BLE_ALERT_H2S_CRITICAL:    alert_str = "H2S_CRIT"; break;
    case BLE_ALERT_MQ135_WARNING:   alert_str = "MQ135_WRN";break;
    case BLE_ALERT_MQ135_DANGER:    alert_str = "MQ135_DNG";break;
    case BLE_ALERT_MQ7_WARNING:     alert_str = "CO_WARN";  break;
    case BLE_ALERT_MQ7_DANGER:      alert_str = "CO_DNGR";  break;
    case BLE_ALERT_FALL_DETECTED:   alert_str = "FALL";     break;
    case BLE_ALERT_WORKER_INACTIVE: alert_str = "INACTIVE"; break;
    case BLE_ALERT_HR_LOW_WARNING:  alert_str = "HR_LOW";   break;
    case BLE_ALERT_HR_LOW_CRITICAL: alert_str = "HR_CRIT";  break;
    case BLE_ALERT_HR_HIGH_WARNING: alert_str = "HR_HIGH";  break;
    case BLE_ALERT_HR_HIGH_CRITICAL:alert_str = "HR_HCRIT"; break;
    case BLE_ALERT_SPO2_LOW:        alert_str = "SPO2_LOW"; break;
    default:                        alert_str = "UNKNOWN";  break;
    }

    snprintf(text, sizeof(text),
             "%s|H2S:%d|MQ:%d|CO:%d|HR:%d|SPO2:%d",
             alert_str,
             payload->h2s_mv,
             payload->mq135_mv,
             payload->mq7_mv,
             payload->hr_bpm,
             payload->spo2_pct);

    ble_alert_payload_t p;
    memcpy(&p, payload, sizeof(p));
    p.alert_type = (uint8_t)type;
    memcpy(&current_payload, &p, sizeof(p));

    if (!notify_enabled || !current_conn) {
        LOG_DBG("BLE not connected - alert skipped");
        return;
    }

    const struct bt_gatt_attr *attr = &safety_svc.attrs[2];
    strncpy(last_alert_text, text, sizeof(last_alert_text) - 1);
    last_alert_text[sizeof(last_alert_text) - 1] = '\0';

    int ret = bt_gatt_notify(current_conn, attr, text, strlen(text));
    if (ret < 0) {
        LOG_ERR("BLE notify failed: %d", ret);
        return;
    }

    alert_count++;
    LOG_INF("BLE alert sent: %s", text);
}

bool ble_alert_is_connected(void)
{
    return (current_conn != NULL);
}

uint32_t ble_alert_get_count(void)
{
    return alert_count;
}