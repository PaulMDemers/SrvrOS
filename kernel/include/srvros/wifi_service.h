#ifndef SRVROS_WIFI_SERVICE_H
#define SRVROS_WIFI_SERVICE_H
#include <srvros/mt76_selection.h>
#include <srvros/wifi_abi.h>
/* CPU0 serialized calls, no scheduler/blocking/reentry. Syscalls hold IRQs off;
 * initial capture publication must use the same serialization. Presence is a
 * bounded, read-only check: never USB control, polling, allocation or RF work.
 * Context/label must live until remove, including failed refreshes. */
struct wifi_service_provider {
    void *context;
    const char *label;
    bool (*present)(void *);
};
/* Register only after complete native cleanup/ownership proof. An owner ID is
 * never reused during this boot, including after remove/re-register. */
/* A temporary, read-only owner advertises progress without network data.
 * Remove before publishing a verified list under a fresh owner ID. */
uint64_t wifi_service_publish_scanning(const struct wifi_service_provider *);
/* A stopped native receiver can publish a copied, read-only list. The
 * transport groups observations by AP and validates channel and frame
 * integrity. No hardware identifiers or frame pointers enter this API. */
enum { WIFI_OBSERVATION_MAX = 512 };
struct wifi_observation {
    uint8_t ssid[32],size,channel;
    unsigned observations;
    int8_t scan_dbm;
    bool hidden,conflict,privacy,rsn,wpa;
};
uint64_t wifi_service_publish_observations(const struct wifi_service_provider *,
    const struct wifi_observation *,unsigned count);
/* An immutable list lasts for exactly one owner ID. Snapshot returns page
 * zero. Kernel callers may request later pages by absolute row offset. */
int wifi_service_observation_page(uint64_t owner,unsigned offset,struct srv_wifi_snapshot *);
uint64_t wifi_service_publish(const struct wifi_service_provider *,
    const struct mt76_scan_batch *,const struct mt76_selection_io *);
bool wifi_service_refresh(uint64_t,const struct mt76_scan_batch *,const struct mt76_selection_io *);
void wifi_service_remove(uint64_t);
int wifi_service_snapshot(uint64_t,struct srv_wifi_snapshot *);
/* Trial UI admission only; does not accept discovery or authorize RF work. */
bool wifi_service_trial_ready(int,const struct srv_wifi_snapshot *,bool allow_empty);
int wifi_service_select(const struct srv_wifi_select *);
/* A native owner may publish its already validated fixed-channel peer. The
 * syscall only queues an operation. Only the original owner can consume and
 * finish it after its actual RF/IP lifecycle reaches the corresponding state. */
struct mt76_peer5;
struct wifi_service_command { uint64_t serial; unsigned operation; };
/* Optional operator intent belongs to the provider and lives until removal.
 * Accepted requests update it before a concurrent unplug can prune the queue. */
uint64_t wifi_service_publish_connection(const struct wifi_service_provider *,const struct mt76_peer5 *,
                                         bool *connect_requested);
/* Fixed-channel WPA2 network discovered and validated by a native owner. */
uint64_t wifi_service_publish_fixed(const struct wifi_service_provider *,uint64_t generation,
    unsigned channel,const uint8_t *ssid,unsigned size,unsigned observations);
/* A native provider retains the corresponding private BSS identities.
 * The list is immutable until removal. Only that owner can drain a join. */
uint64_t wifi_service_publish_personal(const struct wifi_service_provider *,
    const struct wifi_observation *,unsigned count);
/* One provisioned network, identified by its one immutable row. */
bool wifi_service_provision(uint64_t,void *,unsigned index);
int wifi_service_join(const struct srv_wifi_join *);
int wifi_service_join_save(const struct srv_wifi_join *);
void wifi_service_link(uint64_t id,void *context,uint64_t generation,unsigned state);
bool wifi_service_profiles(uint64_t,void *,uint64_t generation,uint64_t serial,
                           unsigned saved,unsigned offline,bool error);
bool wifi_service_profile_result(uint64_t,void *,unsigned saved,bool error);
bool wifi_service_take_management(uint64_t,void *,unsigned *operation,unsigned *index);
bool wifi_service_remember(uint64_t,void *);
bool wifi_service_take_join(uint64_t,void *,struct wifi_service_command *,struct srv_wifi_join *);
int wifi_service_request(unsigned operation,const struct srv_wifi_select *);
bool wifi_service_take(uint64_t,void *,struct wifi_service_command *);
bool wifi_service_finish(uint64_t,void *,const struct wifi_service_command *,bool success);
/* Complete a proven disconnect and retire requests from the previous view. */
bool wifi_service_rearm_connection(uint64_t,void *,const struct wifi_service_command *,uint64_t next_generation);
/* Rearm the exact failed Connect only after the provider proves cleanup. */
bool wifi_service_retry_connection(uint64_t,void *,const struct wifi_service_command *,uint64_t next_generation);
void wifi_service_seal_connection(uint64_t,void *,bool success);
struct wifi_service_counts { uint64_t published,reads,selected,stale,refused,removed; };
/* Anonymous boot-lifetime totals, saturating; same serialized CPU0 contract. */
void wifi_service_counts(struct wifi_service_counts *);
#endif
