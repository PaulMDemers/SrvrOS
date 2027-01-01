#ifndef SRVROS_CONSOLE_H
#define SRVROS_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct limine_framebuffer;

struct console_display_info {
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    uint16_t bpp;
    uint16_t memory_model;
    uint16_t red_mask_size;
    uint16_t red_mask_shift;
    uint16_t green_mask_size;
    uint16_t green_mask_shift;
    uint16_t blue_mask_size;
    uint16_t blue_mask_shift;
    uint16_t reserved;
};

struct console_stats {
    uint64_t bytes_received;
    uint64_t scrolls;
    uint64_t presents;
    uint64_t cells_painted;
    uint64_t framebuffer_bytes_written;
};
/* Physical console input routes Ctrl-C as a signal only in ISIG mode. */
bool console_flush_signals(void);
unsigned console_input_signal(unsigned char c);
bool console_input_signals_enabled(void);
void console_write_n(const char *s, size_t length);
/* Eligibility is checked under the existing short log-record IRQ exclusion,
 * before each irreversible append. Already accepted records finish rendering
 * with normal IRQ granularity. Returns the accepted byte prefix. */
size_t console_write_n_checked(const char *,size_t,bool (*eligible)(void *),void *context);
void console_flush(void);
void console_emergency(void);
bool console_sync(void);
void console_enable_deferred(void);
void console_get_stats(struct console_stats *out);
bool console_set_serial_output(bool enabled);
bool console_blit_rgb_scaled(uint64_t x, uint64_t y, uint64_t width, uint64_t height,
    const uint32_t *rgb_pixels, uint64_t stride, uint64_t scale);
bool console_blit_rgb_scaled_for(uint64_t pid, uint64_t x, uint64_t y, uint64_t width,
    uint64_t height, const uint32_t *rgb_pixels, uint64_t stride, uint64_t scale);
void console_init(struct limine_framebuffer *framebuffer);
/* Boot-time only: integer text scaling 1..3; graphics pixel APIs are unchanged.
 * Invalid scale refuses framebuffer text. No live font/viewport mutation. */
void console_init_scaled(struct limine_framebuffer *framebuffer, uint64_t scale);
void console_set_graphics_framebuffer(struct limine_framebuffer *framebuffer);
void console_clear(void);
void console_set_framebuffer_muted(bool muted);
void console_set_framebuffer_muted_owner(uint64_t owner_pid, bool muted);
void console_release_framebuffer_mute_owner(uint64_t owner_pid);
bool console_framebuffer_muted(void);
bool console_framebuffer_muted_by(uint64_t pid);
bool console_framebuffer_owned_by(uint64_t pid);
bool console_claim_scoped_framebuffer(uint64_t pid);
void console_get_size(uint64_t *columns_out, uint64_t *rows_out);
void console_set_cursor(uint64_t x, uint64_t y);
void console_putc(char c);
void console_write(const char *s);
void console_write_hex64(uint64_t value);
void console_write_dec(uint64_t value);
/* Numeric conversions use 64-bit arguments: %d int64_t, %u/%x uint64_t. */
void console_printf(const char *fmt, ...);
bool console_framebuffer_info(uint64_t *width_out, uint64_t *height_out, uint64_t *pitch_out);
bool console_display_info(struct console_display_info *info);
bool console_put_pixel(uint64_t x, uint64_t y, uint32_t rgb);
bool console_fill_rectangle(uint64_t x, uint64_t y, uint64_t width, uint64_t height, uint32_t rgb);
bool console_put_pixel_for(uint64_t pid, uint64_t x, uint64_t y, uint32_t rgb);
bool console_fill_rectangle_for(uint64_t pid, uint64_t x, uint64_t y, uint64_t width,
    uint64_t height, uint32_t rgb);
bool console_blit_rgb(uint64_t x, uint64_t y, uint64_t width, uint64_t height,
    const uint32_t *rgb_pixels, uint64_t stride);

#endif
