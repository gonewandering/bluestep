#include "transport_ble.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

#define LINE_MAX_LEN 200
// Text that is not followed by a newline is run as a command after this pause. A serial
// terminal ends each line with a newline; a plain GATT tool writes the bare command.
#define LINE_IDLE_MS 300

static const char* TAG = "ble";

// Nordic UART Service, UUIDs in little-endian byte order.
static const ble_uuid128_t kSvcUuid = BLE_UUID128_INIT(
    0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x01, 0x00, 0x40, 0x6E);
static const ble_uuid128_t kRxUuid = BLE_UUID128_INIT(
    0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x02, 0x00, 0x40, 0x6E);
static const ble_uuid128_t kTxUuid = BLE_UUID128_INIT(
    0x9E, 0xCA, 0xDC, 0x24, 0x0E, 0xE5, 0xA9, 0xE0, 0x93, 0xF3, 0xA3, 0xB5, 0x03, 0x00, 0x40, 0x6E);

static ble_line_handler_t s_handler;
static char* s_reply;
static size_t s_reply_size;
static char s_name[24];
static uint8_t s_addr_type;
static uint16_t s_conn = BLE_HS_CONN_HANDLE_NONE;
static uint16_t s_tx_handle;
static bool s_subscribed;
static StreamBufferHandle_t s_rx;  // received bytes, from the NimBLE host task to the worker

static void advertise(void);

static int rx_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt,
                     void* arg) {
    (void)conn_handle;
    (void)attr_handle;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;

    uint8_t data[LINE_MAX_LEN];
    uint16_t len = 0;
    if (ble_hs_mbuf_to_flat(ctxt->om, data, sizeof(data), &len) != 0) {
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    }
    // Lines are put together by the worker task. If it has fallen behind, the rest is dropped.
    if (xStreamBufferSend(s_rx, data, len, 0) != len) ESP_LOGW(TAG, "receive buffer full");
    return 0;
}

static int tx_access(uint16_t conn_handle, uint16_t attr_handle, struct ble_gatt_access_ctxt* ctxt,
                     void* arg) {
    (void)conn_handle;
    (void)attr_handle;
    (void)ctxt;
    (void)arg;
    return BLE_ATT_ERR_READ_NOT_PERMITTED;  // notify only
}

static const struct ble_gatt_svc_def kServices[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &kSvcUuid.u,
        .characteristics =
            (struct ble_gatt_chr_def[]){
                {
                    .uuid = &kRxUuid.u,
                    .access_cb = rx_access,
                    .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
                },
                {
                    .uuid = &kTxUuid.u,
                    .access_cb = tx_access,
                    .val_handle = &s_tx_handle,
                    .flags = BLE_GATT_CHR_F_NOTIFY,
                },
                {0},
            },
    },
    {0},
};

static int gap_event(struct ble_gap_event* event, void* arg) {
    (void)arg;
    switch (event->type) {
        case BLE_GAP_EVENT_CONNECT:
            if (event->connect.status == 0) {
                s_conn = event->connect.conn_handle;
                ESP_LOGI(TAG, "connected");
            } else {
                advertise();
            }
            break;
        case BLE_GAP_EVENT_DISCONNECT:
            s_conn = BLE_HS_CONN_HANDLE_NONE;
            s_subscribed = false;
            ESP_LOGI(TAG, "disconnected");
            advertise();
            break;
        case BLE_GAP_EVENT_ADV_COMPLETE:
            advertise();
            break;
        case BLE_GAP_EVENT_SUBSCRIBE:
            if (event->subscribe.attr_handle == s_tx_handle) {
                s_subscribed = event->subscribe.cur_notify;
            }
            break;
        default:
            break;
    }
    return 0;
}

static void advertise(void) {
    struct ble_hs_adv_fields fields;
    memset(&fields, 0, sizeof(fields));
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.name = (const uint8_t*)s_name;
    fields.name_len = (uint8_t)strlen(s_name);
    fields.name_is_complete = 1;
    if (ble_gap_adv_set_fields(&fields) != 0) {
        ESP_LOGE(TAG, "advertising data rejected");
        return;
    }
    struct ble_hs_adv_fields rsp;
    memset(&rsp, 0, sizeof(rsp));
    rsp.uuids128 = &kSvcUuid;
    rsp.num_uuids128 = 1;
    rsp.uuids128_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&rsp);

    struct ble_gap_adv_params params;
    memset(&params, 0, sizeof(params));
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    const int rc = ble_gap_adv_start(s_addr_type, NULL, BLE_HS_FOREVER, &params, gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) ESP_LOGE(TAG, "advertising did not start (%d)", rc);
}

static void on_sync(void) {
    if (ble_hs_util_ensure_addr(0) != 0 || ble_hs_id_infer_auto(0, &s_addr_type) != 0) {
        ESP_LOGE(TAG, "no usable BLE address");
        return;
    }
    advertise();
    ESP_LOGI(TAG, "advertising as %s", s_name);
}

static void on_reset(int reason) {
    ESP_LOGW(TAG, "host reset (%d)", reason);
}

static void host_task(void* arg) {
    (void)arg;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

// Sends text as notifications of at most MTU - 3 bytes.
static void notify(const char* text, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        const uint16_t conn = s_conn;
        if (conn == BLE_HS_CONN_HANDLE_NONE || !s_subscribed) return;
        size_t chunk = (size_t)ble_att_mtu(conn);
        chunk = chunk > 3 ? chunk - 3 : 20;
        if (chunk > len - sent) chunk = len - sent;

        int rc = BLE_HS_ENOMEM;
        for (int attempt = 0; attempt < 100 && rc != 0; ++attempt) {
            struct os_mbuf* om = ble_hs_mbuf_from_flat(text + sent, (uint16_t)chunk);
            rc = om ? ble_gatts_notify_custom(conn, s_tx_handle, om) : BLE_HS_ENOMEM;
            if (rc == BLE_HS_ENOMEM || rc == BLE_HS_EBUSY) {
                vTaskDelay(pdMS_TO_TICKS(5));  // buffers are in flight: let the host drain them
            } else if (rc != 0) {
                return;                        // connection gone
            }
        }
        if (rc != 0) return;
        sent += chunk;
    }
}

// Commands run here rather than in the NimBLE host task, so a long reply cannot stall it.
static void worker_task(void* arg) {
    (void)arg;
    static char line[LINE_MAX_LEN + 1];
    size_t len = 0;
    bool overflow = false;
    for (;;) {
        // With part of a line in hand, wait only for the idle time; otherwise for ever.
        const TickType_t wait = (len > 0 || overflow) ? pdMS_TO_TICKS(LINE_IDLE_MS) : portMAX_DELAY;
        char ch = 0;
        const bool got = xStreamBufferReceive(s_rx, &ch, 1, wait) == 1;
        if (got && ch != '\n' && ch != '\r') {
            if (len < LINE_MAX_LEN) line[len++] = ch; else overflow = true;
            continue;
        }
        if (len == 0 && !overflow) continue;  // empty line
        if (overflow) {
            strcpy(s_reply, "err line too long");
        } else {
            line[len] = '\0';
            s_handler(line, s_reply, s_reply_size - 1);
        }
        len = 0;
        overflow = false;
        const size_t reply_len = strlen(s_reply);
        s_reply[reply_len] = '\n';
        notify(s_reply, reply_len + 1);
    }
}

void ble_transport_start(const char* device_name, ble_line_handler_t handler, size_t reply_size) {
    s_handler = handler;
    s_reply_size = reply_size + 1;  // room for the trailing newline
    s_reply = malloc(s_reply_size);
    s_rx = xStreamBufferCreate(2 * LINE_MAX_LEN, 1);
    if (!handler || !s_reply || !s_rx) {
        ESP_LOGE(TAG, "out of memory");
        return;
    }
    strlcpy(s_name, device_name ? device_name : "BT-Step", sizeof(s_name));

    if (nimble_port_init() != ESP_OK) {
        ESP_LOGE(TAG, "NimBLE init failed");
        return;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.reset_cb = on_reset;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    if (ble_gatts_count_cfg(kServices) != 0 || ble_gatts_add_svcs(kServices) != 0) {
        ESP_LOGE(TAG, "GATT table rejected");
        return;
    }
    ble_svc_gap_device_name_set(s_name);
    xTaskCreate(worker_task, "ble_cmd", 4096, NULL, 5, NULL);
    nimble_port_freertos_init(host_task);
}
