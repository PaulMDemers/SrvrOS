#pragma once
#include "bcm4360_sta.h"

struct limine_memmap_response;
enum { PRO112_R11_SIGNATURE_INDEX=64, PRO112_R11_REVISION_INDEX=65,
       PRO112_R11_MAC_INDEX=72, PRO112_R11_FOOTER_INDEX=233 };
enum { PRO112_ROM_WORDS=76, PRO112_ROM_READS=87, PRO112_CC_READS=4,
       PRO112_CC_WITH_SROM=PRO112_CC_READS+1, PRO112_CC_WITH_CHIPCONTROL=PRO112_CC_WITH_SROM+1 };
struct pro112_stop_receipt {
    unsigned port_status, cfg_reads, offsets[24], requests, offset, value;
    unsigned simulated_window, replies, chip, erom, rom_reads, rom_words;
    unsigned wrapper_request, wrapper_offset, simulated_wrapper, pci_header, cc_reads;
    uint32_t cc_values[PRO112_CC_READS];
    unsigned core_steps, pi_reads, pi_word, srom_reads, srom_control;
    unsigned completed_reads, chipcontrol_width, chipcontrol_reads, chipcontrol;
    unsigned denied_write_width, denied_write_value;
    unsigned shadow_request_width, shadow_reads;
    /* Captured words 2, 3, 64 and 65. Other replies are synthetic. */
    uint16_t shadow_words[PRO112_R11_FOOTER_INDEX+1];
    unsigned refused, detail, allocated, peak, timers, callbacks;
    bool entered, interrupted, timed_out, unexpected, scrubbed;
    bool exit_unmapped, exit_stable, expected_stop;
};

/* Boot CPU only, before other clients. The first caller consumes the
 * attempt even on admission failure. No return value permits live I/O. */
const struct pro112_stop_receipt *pro112_owner_once(const struct limine_memmap_response *);

/* Alternative observation with two pinned, previously captured words.
 * All entry points share the same single attempt. */
const struct pro112_stop_receipt *pro112_chipcommon_once(const struct limine_memmap_response *,
                                                        uint32_t chip,uint32_t erom);

/* Private EROM capture in CPU memory. No caller address is given to STA. */
const struct pro112_stop_receipt *pro112_erom_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count);

/* Captured ChipCommon words in STA order: status, capabilities, extended
 * capabilities and PMU capabilities. Stop before the next primary selection. */
const struct pro112_stop_receipt *pro112_return_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc);

/* One independently captured Gen2 shadow halfword after selector 16. */
const struct pro112_stop_receipt *pro112_pciepi_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi);

/* Five captured ChipCommon words. The last is serial ROM control,
 * exposed only after the Gen2 read and requests 17 through 22. */
const struct pro112_stop_receipt *pro112_srom_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi);

/* Same inputs as the serial ROM stop. Record the next ChipControl
 * request without loading a register or returning a synthetic value. */
const struct pro112_stop_receipt *pro112_chipcontrol_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi);

/* Require a sixth measured dword. Refuse the next primary selection
 * before either simulated window changes. */
const struct pro112_stop_receipt *pro112_after_chipcontrol_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi);

/* Same six words. Model D11 selectors 27 and 28, then refuse the
 * first serial ROM shadow load. No board contents are supplied. */
const struct pro112_stop_receipt *pro112_d11_pair_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi);

/* Return only the synthetic host fixture's first R11 halfword in RAM.
 * No board image input. Stop before the second halfword load. */
const struct pro112_stop_receipt *pro112_synthetic_shadow_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi);

/* Same inputs. Supply synthetic words 0 and 1 in order, then refuse
 * the 16-bit request at BAR0 +0x3804 before loading word 2. */
const struct pro112_stop_receipt *pro112_synthetic_shadow_pair_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi);

/* Require a separate shadow product sample. Withhold the vendor at +0x3806. */
const struct pro112_stop_receipt *pro112_shadow_product_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product);

/* Supply both captured R11 IDs. Withhold word 4 at +0x3808. */
const struct pro112_stop_receipt *pro112_shadow_vendor_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* After both captured IDs, return synthetic 0x0000 at +0x3808 once.
 * Refuse the next halfword at +0x380a. */
const struct pro112_stop_receipt *pro112_synthetic_word4_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 at +0x3808 and +0x380a once each.
 * Refuse the next halfword at +0x380c. */
const struct pro112_stop_receipt *pro112_synthetic_word5_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 at +0x3808, +0x380a and +0x380c once each.
 * Refuse the next halfword at +0x380e. */
const struct pro112_stop_receipt *pro112_synthetic_word6_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x380e.
 * Refuse the next halfword at +0x3810. */
const struct pro112_stop_receipt *pro112_synthetic_word7_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3810.
 * Refuse the next halfword at +0x3812. */
const struct pro112_stop_receipt *pro112_synthetic_word8_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3812.
 * Refuse the next halfword at +0x3814. */
const struct pro112_stop_receipt *pro112_synthetic_word9_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3814.
 * Refuse the next halfword at +0x3816. */
const struct pro112_stop_receipt *pro112_synthetic_word10_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3816.
 * Refuse the next halfword at +0x3818. */
const struct pro112_stop_receipt *pro112_synthetic_word11_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3818.
 * Refuse the next halfword at +0x381a. */
const struct pro112_stop_receipt *pro112_synthetic_word12_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x381a.
 * Refuse the next halfword at +0x381c. */
const struct pro112_stop_receipt *pro112_synthetic_word13_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x381c.
 * Refuse the next halfword at +0x381e. */
const struct pro112_stop_receipt *pro112_synthetic_word14_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x381e.
 * Refuse the next halfword at +0x3820. */
const struct pro112_stop_receipt *pro112_synthetic_word15_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3820.
 * Refuse the next halfword at +0x3822. */
const struct pro112_stop_receipt *pro112_synthetic_word16_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3822.
 * Refuse the next halfword at +0x3824. */
const struct pro112_stop_receipt *pro112_synthetic_word17_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3824.
 * Refuse the next halfword at +0x3826. */
const struct pro112_stop_receipt *pro112_synthetic_word18_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3826.
 * Refuse the next halfword at +0x3828. */
const struct pro112_stop_receipt *pro112_synthetic_word19_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3828.
 * Refuse the next halfword at +0x382a. */
const struct pro112_stop_receipt *pro112_synthetic_word20_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x382a.
 * Refuse the next halfword at +0x382c. */
const struct pro112_stop_receipt *pro112_synthetic_word21_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x382c.
 * Refuse the next halfword at +0x382e. */
const struct pro112_stop_receipt *pro112_synthetic_word22_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x382e.
 * Refuse the next halfword at +0x3830. */
const struct pro112_stop_receipt *pro112_synthetic_word23_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Return synthetic 0x0000 once per halfword from +0x3808 through +0x3830.
 * Refuse the next halfword at +0x3832. */
const struct pro112_stop_receipt *pro112_synthetic_word24_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Extend the word 24 control with synthetic zero halfwords 25..63.
 * Refuse the signature at +0x3880 without loading it. */
const struct pro112_stop_receipt *pro112_before_r11_signature_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor);

/* Require the verified R11 signature and revision. Supply synthetic zeros
 * for words 66..71. Refuse the first station address word at +0x3890. */
const struct pro112_stop_receipt *pro112_before_r11_mac_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision);

/* Two fixed synthetic station fixtures only. Stop before the format/CRC
 * halfword at +0x39d2. No station address or arbitrary image input. */
const struct pro112_stop_receipt *pro112_before_r11_footer_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision,bool empty_mac);

/* Compute the selected fixture's R11 footer. Refuse the ChipCommon
 * primary selector at request 29 before changing the D11 window. */
const struct pro112_stop_receipt *pro112_before_selector29_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision,bool empty_mac);

/* Model the return to ChipCommon in private RAM. Observe the attempted
 * ChipControl echo at +0x28 without performing any register store. */
const struct pro112_stop_receipt *pro112_before_chipcontrol_write_once(const struct limine_memmap_response *,
    uint32_t chip,uint32_t erom,const uint32_t *words,size_t count,const uint32_t *cc,size_t ncc,
    uint16_t pi,uint16_t product,uint16_t vendor,uint16_t signature,uint16_t revision,bool empty_mac);

#ifdef SRVROS_PRO112_OWNER
/* Dedicated adapter linkage. The ordinary Air adapter cannot satisfy it. */
bool pro112_owner_read(uintptr_t address,unsigned window,unsigned width);
void pro112_owner_write_attempt(uintptr_t address,unsigned window,unsigned width,unsigned value);
bool pro112_owner_take(const struct sta_bus *,struct sta_result *);
bool pro112_stop_attach(const struct sta_bus *,struct sta_result *);
#endif
