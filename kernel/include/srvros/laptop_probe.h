#ifndef SRVROS_LAPTOP_PROBE_H
#define SRVROS_LAPTOP_PROBE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
struct laptop_resources { uint16_t status,data,pm1_control,gpe_enable;uint8_t gpe_mask; };
struct laptop_backlight { uint32_t duty,period;unsigned mode; }; /* 0 unsupported, 1 CPU, 2 PCH */
bool laptop_resources_parse(struct laptop_resources *out,const uint8_t *ecdt,size_t ec_size,const uint8_t *fadt,size_t fa_size);
/* Exact reference Air, read-only S3 inventory. Returns zero on mismatch. */
uint64_t laptop_air72_sleep_resources(uint16_t gpu,uint16_t pch,uint32_t subsystem,
    const uint8_t *d,size_t dn,const uint8_t *e,size_t en,const uint8_t *f,size_t fn);
bool laptop_firmware_match(const uint8_t *dsdt,size_t size);
bool laptop_pro_display_match(uint16_t gpu,uint16_t pch,const uint8_t *dsdt,size_t size);
bool laptop_pro121_firmware_match(uint16_t gpu,uint16_t pch,const uint8_t *dsdt,size_t size);
bool laptop_pro81_firmware_match(uint16_t gpu,uint16_t pch,const uint8_t *dsdt,size_t size);
uint64_t laptop_pro81_pwm_base(void);
void laptop_pro81_brightness_init(void);
void laptop_pro121_brightness_init(void);
bool laptop_pro121_identity(void);
bool laptop_air61_display_match(uint16_t gpu,uint16_t pch,const uint8_t *dsdt,size_t size);
bool laptop_air62_probe_match(uint16_t gpu,uint16_t pch,uint32_t subsystem,const uint8_t *dsdt,size_t size);
struct laptop_backlight laptop_backlight_decode(uint32_t cpu_control,uint32_t cpu_duty,uint32_t pch_control,uint32_t pch_duty);
bool laptop_air61_power_resources(uint16_t gpu,uint16_t pch,const uint8_t *dsdt,size_t dn,const uint8_t *ecdt,size_t en,const uint8_t *fadt,size_t fn);
bool laptop_air71_power_resources(uint16_t gpu, uint16_t pch, uint32_t subsystem,
    const uint8_t *dsdt, size_t dn, const uint8_t *ecdt, size_t en, const uint8_t *fadt, size_t fn);
void laptop_battery_preflight(bool air71); /* Passive PM1/GPE/EC status only; no EC data reads. */
void laptop_probe(void); /* Read-only, opt-in; no EC commands, AML or PWM writes. */
struct air62_pwm_sample {
    uint32_t cpu, cpu_duty, pch, pch_duty;
    bool sampled, bound, released;
};
struct air62_pwm_sample laptop_air62_brightness_start(void);
bool laptop_air62_brightness_release(void);
void laptop_brightness_init(void); /* Opt-in provider discovery; no brightness write. */
#endif
