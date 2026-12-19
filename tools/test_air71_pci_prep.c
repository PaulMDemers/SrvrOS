#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static struct {bool owned; uint64_t last;} backstop;
static uint64_t allidle_rtc_irqs,joint_irqs,finish;
static unsigned scans;
static bool route,quiet,allowed;
static bool rtc_enabled(void){return route;}
static bool jt_quiet(void){return quiet;}
static uint64_t timer_monotonic_us(void){return finish+backstop.last;}
#include "../kernel/diagnostics/air71_pci_prep.inc"
static bool late_irq;
bool air71_prepare_pci(void){
    assert(!scans++);
    if(late_irq)quiet=false;
    return allowed;
}
static void reset(void){
    memset(&pci_prep,0,sizeof pci_prep);
    backstop.owned=route=quiet=allowed=true;
    backstop.last=2000000;
    finish=979999;
    allidle_rtc_irqs=1;
    joint_irqs=33;
    late_irq=false;
    scans=0;
}
int main(void){
    reset();assert(pci_prep_run(900000) && pci_prep.complete && scans==1);
    assert(!pci_prep_run(900001) && scans==1);
    reset();assert(pci_prep_run(919999));
    reset();assert(!pci_prep_run(899999) && !scans);
    reset();assert(!pci_prep_run(920000) && !scans);
    reset();finish=980000;assert(!pci_prep_run(900000));
    reset();finish=900000;assert(!pci_prep_run(900000));
    reset();backstop.owned=false;assert(!pci_prep_run(900000) && !scans);
    reset();allidle_rtc_irqs=2;assert(!pci_prep_run(900000) && !scans);
    reset();joint_irqs=34;assert(!pci_prep_run(900000) && !scans);
    reset();route=false;assert(!pci_prep_run(900000) && !scans);
    reset();quiet=false;assert(!pci_prep_run(900000) && !scans);
    reset();allowed=false;assert(!pci_prep_run(900000) && scans==1);
    reset();late_irq=true;assert(!pci_prep_run(900000) && !pci_prep.complete);
    puts("PASS PCI preparation timing boundaries, ownership, IRQ drift and single scan");
}
