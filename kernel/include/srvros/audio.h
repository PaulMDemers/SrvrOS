#ifndef SRVROS_AUDIO_H
#define SRVROS_AUDIO_H
#include <srvros/hda_core.h>
#include <stdbool.h>
#include <stdint.h>
struct srv_audio_status;
struct srv_pcm_status;
void audio_init(void);
void audio_init_pro112_home(void);
void audio_init_air71(void);
void audio_init_air72(void);
/* Single CPU, Home held. Park idle audio before PCI capture. */
bool audio_air72_park(void);
bool audio_air72_restore(void);
bool audio_home_finish(void);
void audio_init_air62(bool listening_trial);
struct audio_trial_stats { unsigned inserted, removed, speaker_tests, headphone_tests, muted_tests, volume_changes, mutes; };
struct audio_trial_stats audio_trial_snapshot(struct srv_audio_status *out);
void audio_init_pro81(void);
void audio_init_pro121(void);
bool audio_pro81_quiet(void);
/* Boot CPU, IRQs disabled. Idle streams only, retain the BDL and worker. */
bool audio_pro81_park(void);
bool audio_pro81_restore(bool woke);
void audio_status(struct srv_audio_status *);
int audio_request(unsigned operation,unsigned value);
void audio_print_status(void);
int64_t audio_stream_request(uint64_t pid,unsigned op,uint64_t handle,void *data,uint64_t length);
void audio_process_cleanup(uint64_t pid);
void audio_stream_snapshot(struct srv_pcm_status *out,uint64_t *owner);
#endif
