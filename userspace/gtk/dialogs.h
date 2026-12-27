#pragma once

#include <gtk/gtk.h>

GtkDialog *editor_dialog(GtkWindow *parent, const char *title, const char *action);
char *choose_document(GtkWindow *parent, const char *current, gboolean save);
