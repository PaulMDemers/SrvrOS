#include <srvros/intel_bdw_blitter.h>

enum { PAGE = 4096 };

static uint64_t vm_base(const struct bdw_blitter_image *image)
{
    return image->physical + BDW_BLITTER_GLOBAL_PAGES*PAGE;
}

static uint64_t command_end(const struct bdw_blitter_image *image)
{
    const struct scanout_interval *loan = image->boot_loan;
    const struct intel_bdw_bcs_context_config *c = &image->config;
    if (!loan) return image->boot_driver || image->loan_serial ? 0 : c->aperture_bytes;
    if (!display_access_pinned(&image->boot_display) ||
        !scanout_interval_driver_gpu_loan_held(loan,image->boot_driver,image->loan_serial) ||
        loan->aperture_bytes != c->aperture_bytes || c->fence_begin || c->nonce != image->loan_serial ||
        loan->fence_end != c->fence_end || loan->pages.pages != BDW_BLITTER_GLOBAL_PAGES ||
        (uint64_t)loan->pages.first*PAGE != c->ring_gpu)
        return 0;
    /* Broadwell RING_BUFFER_START requires address bits 31:29 clear.
     * Keep the whole command image below that boundary. */
    const uint64_t end = c->ring_gpu + BDW_BLITTER_GLOBAL_PAGES*PAGE;
    return end <= (1ull<<29) ? end : 0;
}

static bool layout(const struct bdw_blitter_image *image)
{
    const struct intel_bdw_bcs_context_config *c = &image->config;
    return image->global && !((uintptr_t)image->global & (PAGE-1)) && image->vm &&
           (uintptr_t)image->global <= UINTPTR_MAX-(BDW_BLITTER_GLOBAL_PAGES+BDW_PRIVATE_PAGES)*PAGE &&
           (uintptr_t)image->vm == (uintptr_t)image->global+BDW_BLITTER_GLOBAL_PAGES*PAGE &&
           image->physical >= 0x100000 && !(image->physical & (PAGE-1)) &&
           image->physical <= (1ull<<32)-(BDW_BLITTER_GLOBAL_PAGES+BDW_PRIVATE_PAGES)*PAGE &&
           c->ring_gpu <= (1ull<<32)-BDW_BLITTER_GLOBAL_PAGES*PAGE &&
           c->ring_gpu+BDW_BLITTER_GLOBAL_PAGES*PAGE <= command_end(image) &&
           (c->ring_gpu>=c->fence_end || c->ring_gpu+BDW_BLITTER_GLOBAL_PAGES*PAGE<=c->fence_begin) &&
           c->context_gpu == c->ring_gpu+PAGE && c->completion_gpu == c->ring_gpu+3*PAGE &&
           image->epoch && (image->boot_loan || c->nonce == image->epoch);
}

static bool prepare(struct bdw_blitter_image *image,const struct intel_bdw_bcs_context_config *config,
                    volatile uint32_t *global,volatile struct bdw_private_vm_image *vm,
                    uint64_t physical,uint64_t epoch,const struct scanout_interval *loan,const void *driver,
                    const struct display_access_token *display)
{
    if (!image || !config || image->global) return false;
    struct bdw_blitter_image next = {.config=*config,.global=global,.vm=vm,.physical=physical,.epoch=epoch,
        .boot_loan=loan,.boot_driver=driver,.loan_serial=loan ? loan->serial : 0};
    if (display) next.boot_display = *display;
    if (!layout(&next)) return false;
    /* The context encoder takes a GPU address ceiling. Store the actual CPU
     * aperture bounds in the original config used by hardware publishers. */
    struct intel_bdw_bcs_context_config encoding = next.config;
    encoding.aperture_bytes = command_end(&next);
    if (!intel_bdw_marker_vm_build(vm,vm_base(&next),next.config.nonce) ||
        !intel_bdw_bcs_marker_context_build(&encoding,vm_base(&next)+BDW_PRIVATE_PD*PAGE,global,&next.descriptor))
        return false;
    *image=next;
    return true;
}

bool intel_bdw_blitter_prepare(struct bdw_blitter_image *image,const struct intel_bdw_bcs_context_config *config,
                              volatile uint32_t *global,volatile struct bdw_private_vm_image *vm,
                              uint64_t physical,uint64_t epoch)
{
    return prepare(image,config,global,vm,physical,epoch,0,0,0);
}

bool intel_bdw_blitter_prepare_boot(struct bdw_blitter_image *image,const struct intel_bdw_bcs_context_config *config,
                                   volatile uint32_t *global,volatile struct bdw_private_vm_image *vm,
                                   uint64_t physical,uint64_t epoch,
                                   const struct scanout_interval *loan,const void *driver,
                                   const struct display_access_token *display)
{
    return loan && driver && display && prepare(image,config,global,vm,physical,epoch,loan,driver,display);
}

bool intel_bdw_blitter_verify(const struct bdw_blitter_image *image)
{
    if (!image || !layout(image)) return false;
    struct intel_bdw_bcs_context_config encoding = image->config;
    encoding.aperture_bytes = command_end(image);
    return intel_bdw_marker_vm_verify(image->vm,vm_base(image),image->config.nonce) &&
           intel_bdw_bcs_marker_context_verify(&encoding,vm_base(image)+BDW_PRIVATE_PD*PAGE,
                                               image->global,image->descriptor);
}
