#pragma once
#include <srvros/desk_connection.h>
#include <srvros/document_dialog.h>

/* A single native modal per private bridge. The client endpoint is
 * blocking, the bridge endpoint shares the desktop dispatch loop. */
int dialog_channel(int *client);
int dialog_interest(struct srv_gui_wait *wait);
void dialog_pump(struct desk_app *parent);
int dialog_event(struct desk_app *window, const struct desk_packet *packet);
int dialog_dispose(void);
int dialog_owns_parent(const struct desk_app *parent);
void dialog_shutdown(void);
