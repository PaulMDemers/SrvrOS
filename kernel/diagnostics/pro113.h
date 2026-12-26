#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
bool pro113_board(void);
bool pro113_table(const uint8_t *data,size_t size);
bool pro113_identify(void);
bool pro113_admitted(void);
void pro113_panel_open(void);
int pro113_percent(unsigned percent);
void pro113_panel_close(void);
void gui_light_pro113(void);
void pro113_keys_select(void);
bool pro113_keys_selected(void);
void pro113_range_select(void);
bool pro113_range_selected(void);
void xhci_pro113_snapshot(void);
void xhci_pro113_handoff(void);
void xhci_pro113_trace_request(void);
void xhci_pro113_trace_boot(void);
void xhci_pro113_trace_stop(bool stopped);
