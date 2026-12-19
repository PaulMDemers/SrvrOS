#include <srvros/retina_trace.h>

/* Both the VM and native paths pack damage. Only native reaches scanout.
 * Frame i here is deskd presentation i+1. The firmware flip has no client. */
static void pipeline112_report(void) {
    for (unsigned i=0;i<broker112.frames;i+=20) {
        char data[20*9+1],*p=data;
        for (unsigned j=i;j<i+20 && j<broker112.frames;j++) {
            const struct pipeline112_frame *f=&pipeline112[j];
            p=retina_field(p,f->candidates);
            p=retina_field(p,f->writes>>16);
            p=retina_field(p,f->writes&65535);
        }
        *p=0;
        console_printf("reuse112-k: %u %s\n",(uint64_t)i+1,data);
    }
    for (unsigned i=0;i<broker112.frames;i+=6) {
        char data[6*10*3+1],*p=data;
        for (unsigned j=i;j<i+6 && j<broker112.frames;j++) {
            const struct pipeline112_frame *f=&pipeline112[j];
            uint64_t gap=j ? f->entry-pipeline112[j-1].complete : 0;
            p=retina_field(p,gap>>16);
            p=retina_field(p,gap&65535);
            p=retina_field(p,f->tiles);
            p=retina_field(p,f->packed-f->entry);
            p=retina_field(p,broker112.vm ? 0 : f->checked-f->packed);
            p=retina_field(p,f->copied-f->checked);
            p=retina_field(p,f->guarded-f->copied);
            p=retina_field(p,f->armed-f->guarded);
            p=retina_field(p,f->accepted-f->armed);
            p=retina_field(p,broker112.vm ? 0 : f->complete-f->accepted);
        }
        *p=0;
        console_printf("pipe112-k: %u %s\n",(uint64_t)i+1,data);
    }
}
