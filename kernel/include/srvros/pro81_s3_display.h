#ifndef SRVROS_PRO81_S3_DISPLAY_H
#define SRVROS_PRO81_S3_DISPLAY_H

#include <stdbool.h>

struct limine_framebuffer;

bool pro81_s3_display_capture(const struct limine_framebuffer *fb);
bool pro81_s3_display_restore(void);
bool pro81_s3_display_mappings_clean(void);

#endif
