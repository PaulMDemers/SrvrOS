#ifndef SRVROS_WIFI_ABI_H
#define SRVROS_WIFI_ABI_H
#include <stdint.h>
#define SRV_WIFI_VERSION 1
#define SRV_WIFI_ROWS 24
#define SRV_WIFI_ADAPTERS 4
#define SRV_WIFI_NONE UINT32_MAX
#define SRV_WIFI_SNAPSHOT 0
#define SRV_WIFI_SELECT 1
#define SRV_WIFI_CONNECT 2
#define SRV_WIFI_DISCONNECT 3
#define SRV_WIFI_JOIN_PSK 4
#define SRV_WIFI_JOIN_SAVE 5
#define SRV_WIFI_RESCAN 6
#define SRV_WIFI_FORGET 7
#define SRV_WIFI_OK 0
#define SRV_WIFI_INVALID 1
#define SRV_WIFI_UNAVAILABLE 2
#define SRV_WIFI_STALE 3
#define SRV_WIFI_HIDDEN 4
#define SRV_WIFI_CONFLICT 5
#define SRV_WIFI_BUSY 6
#define SRV_WIFI_READY 1u
#define SRV_WIFI_CONTROL 2u
#define SRV_WIFI_CONNECTING 4u
#define SRV_WIFI_CONNECTED 8u
#define SRV_WIFI_DISCONNECTING 16u
#define SRV_WIFI_FAILED 32u
#define SRV_WIFI_CLOSED 64u
#define SRV_WIFI_DISCONNECTED 128u
/* Provider present, no generation or rows until discovery completes. */
#define SRV_WIFI_SCANNING 256u
#define SRV_WIFI_PERSONAL 512u
#define SRV_WIFI_PROFILES 1024u
#define SRV_WIFI_STORAGE_ERROR 2048u
#define SRV_WIFI_REFRESH_PENDING 4096u
#define SRV_WIFI_ROW_HIDDEN 1u
#define SRV_WIFI_ROW_CONFLICT 2u
#define SRV_WIFI_ROW_PRIVACY 4u
#define SRV_WIFI_ROW_RSN 8u
#define SRV_WIFI_ROW_WPA 16u
#define SRV_WIFI_ROW_SELECTABLE 32u
#define SRV_WIFI_ROW_PROVISIONED 64u
#define SRV_WIFI_ROW_SAVED 128u
#define SRV_WIFI_ROW_OFFLINE 256u
/* Escaped display text only. No BSSID, credentials, raw IEs or DMA pointers.
 * Flags describe advertisements, not negotiated/authenticated security. */
struct srv_wifi_row {
    uint32_t index,channel,flags,observations;
    char name[129];
    /* Former padding. Zero means unavailable. RSSI is from the survey,
     * link state from recent frames of the connected peer only. */
    int8_t scan_dbm;
#define SRV_WIFI_LINK_RECENT 1u
#define SRV_WIFI_LINK_QUIET 2u
    uint8_t link,reserved[1];
};
struct srv_wifi_snapshot {
    uint64_t version,size,owner,generation,next_owner;
    uint32_t flags,count,selected,adapter_count;
    char adapter[32];
    struct srv_wifi_row row[SRV_WIFI_ROWS];
};
struct srv_wifi_select {
    uint64_t version,size,owner,generation;
    uint32_t index,reserved;
};
/* Write-only request. Never returned by snapshot or persisted by the service.
 * select.size describes the nested selection. Tail bytes must be zero. */
struct srv_wifi_join {
    struct srv_wifi_select select;
    uint8_t length,pass[63];
};
#endif
