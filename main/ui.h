/*
 * DJI Camera Remote Control - Shared Multi-Camera State & Callback Header
 *
 * Defines multi-camera state structures and discovery/wake/NVS callbacks
 * shared across the BLE, protocol logic, and headless C3 application layers.
 */

#ifndef UI_H
#define UI_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "connect_logic.h"
#include "sdkconfig.h"

// Multi-camera support constants
#define NUM_CAMERAS 3

// Camera connection state enum
typedef enum {
    CAM_STATE_UNPAIRED = 0,           /* No camera paired in this slot */
    CAM_STATE_PAIRED_DISCONNECTED,    /* Camera paired but not currently connected */
    CAM_STATE_CONNECTING,             /* Currently attempting to connect */
    CAM_STATE_CONNECTED               /* Camera connected and ready */
} camera_connection_state_t;

typedef struct camera_state_s {
    // Pairing information
    bool is_paired;
    char camera_name[64];
    uint8_t camera_mac[6];
    uint32_t device_id;
    uint8_t mac_addr_len;
    int8_t mac_addr[6];
    uint32_t fw_version;
    uint16_t verify_data;
    uint8_t camera_reserved;

    // Connection and status
    camera_connection_state_t connection_state;
    bool is_connected;
    bool is_initialized;
    uint32_t last_status_timestamp;
    char model_name[64];

    // Camera status fields
    uint8_t camera_mode;
    uint8_t camera_status;
    uint8_t video_resolution;
    uint8_t fps_idx;
    uint8_t eis_mode;
    uint8_t user_mode;
    uint8_t camera_mode_next_flag;
    bool is_recording;
    uint16_t record_time;
    uint16_t timelapse_interval;
    uint32_t remain_capacity;
    uint32_t remain_time;
    uint8_t camera_bat_percentage;
    uint8_t battery_percentage;
    int power_mode;
    bool is_sleeping;
    uint32_t last_sleep_state_change_ms;
    bool pending_start_recording;
    bool snapshot_pending;
    uint32_t last_snapshot_request_ms;
    uint8_t wake_retry_count;

    // New Camera Status Push (1D06) fields
    // camera_supports_new_status_push: Per-slot flag that tracks whether this camera sends 1D06.
    // When true: Video Mode Area uses mode_name/mode_param from 1D06.
    // When false: Video Mode Area uses video_resolution/fps_idx/eis_mode from 1D02.
    // Camera Mode icon is ALWAYS derived from 1D02 camera_mode, regardless of this flag.
    bool camera_supports_new_status_push;
    char mode_name[21];
    char mode_param[21];
    char last_mode_name[21];
    char last_mode_param[21];
} camera_state_t;

// Global camera states array
extern camera_state_t g_camera_states[NUM_CAMERAS];

// UI state structure
typedef struct {
    bool display_needs_update;
} ui_state_t;

// Global UI state
extern ui_state_t g_ui_state;

// Camera index currently being woken (-1 if none)
extern int g_current_wake_camera_index;

// Discovery, wake, NVS, and connection callbacks
void ui_initiate_boot_scan_connections(void);
const char *ui_get_camera_model_name(uint32_t device_id);
esp_err_t save_all_cameras_to_nvs(void);
void wake_queue_notify_camera_woke_up(int camera_index);
void ui_pairing_add_discovered_camera(const char *name, const uint8_t *mac, int8_t rssi, uint32_t device_id);
void ui_pairing_update_discovered_camera_name(const char *name, const uint8_t *mac);

#endif // UI_H