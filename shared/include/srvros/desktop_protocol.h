#ifndef SRVROS_DESKTOP_PROTOCOL_H
#define SRVROS_DESKTOP_PROTOCOL_H
#include <stdint.h>

/* Fixed-size packet carried in gui_message.text. The kernel supplies the
 * envelope source PID. Unknown versions/types are rejected, never guessed. */
#define DESK_PROTOCOL_VERSION 19 /* Cursor appearance preferences. */
/* Window IDs are scoped to the authenticated process/desktop connection.
 * The compatibility wrapper uses ID1; connection windows never reuse IDs. */
#define DESK_DEFAULT_WINDOW 1ull
#define DESK_TRANSPORT_MESSAGE 300
#define DESK_SURFACE_STREAM 1
/* Bounded surfaces cover the initial 1440x900 laptop target. */
#define DESK_MAX_WIDTH 1440
#define DESK_MAX_HEIGHT 900
#define DESK_CLIPBOARD_BYTES 65536
#define DESK_CLIPBOARD_FORMATS 4u
#define DESK_MAX_WINDOWS 16 /* Inline compatibility storage, not dynamic admission. */
#define DESK_REGISTRY_BYTES (8ull*1024*1024)
/* Current admission budgets; distinct pools, not promises of available RAM. */
#define DESK_GUI_QUEUE_BYTES (2ull*1024*1024)
#define DESK_GUI_QUEUE_DEPTH 64
#define DESK_GUI_SURFACE_RECORD_BYTES (256ull*1024)
#define DESK_GUI_PIXEL_BYTES (256ull*1024*1024)
#define DESK_INPUT_QUEUE 64
#define DESK_CACHE_BYTES (96ull*1024*1024)
#define DESK_RELEASE_RETRY 1u
#define DESK_OPEN_CONNECTION 1u
/* Managed windows can request coalesced content bounds. DESK_OUTPUT_VIEW
 * carries desk_output_view in text. All coordinates are logical pixels. */
#define DESK_OPEN_OUTPUT_VIEW 4u
/* Managed toplevels opt in to window state. DESK_CONFIGURE.serial carries
 * the state matching the new surface. STATE.value updates it without a
 * resize. REQUEST.width selects bits to update in value. A resize instead
 * supplies a valid xdg edge in height and echoes the pointer press serial. */
#define DESK_OPEN_WINDOW_STATE 8u
#define DESK_WINDOW_MAXIMIZED 1u
#define DESK_WINDOW_FULLSCREEN 2u
#define DESK_WINDOW_RESIZING 4u
#define DESK_WINDOW_MINIMIZE 8u
/* REQUEST.width == CURSOR selects a transient shape for this generation.
 * Values 1..10 share the native resize edge bits. */
#define DESK_WINDOW_CURSOR 16u
enum desk_pointer_shape {
    DESK_SHAPE_ARROW=0, DESK_SHAPE_TEXT=16, DESK_SHAPE_LINK, DESK_SHAPE_CROSS,
    DESK_SHAPE_COPY, DESK_SHAPE_MOVE, DESK_SHAPE_FORBIDDEN, DESK_SHAPE_DRAG
};
#define DESK_WINDOW_MODES (DESK_WINDOW_MAXIMIZED | DESK_WINDOW_FULLSCREEN | DESK_WINDOW_MINIMIZE)
/* Optional DESK_COMMIT.text payload. The sealed surface always contains
 * a complete frame. Coordinates are logical and relative to the body.
 * Unknown or invalid hints require a full copy, as does a new generation. */
#define DESK_COMMIT_RECT_V1 0x314d4144u
struct desk_commit_rect {
    uint32_t tag, x, y, width, height;
};
struct desk_output_view {
    int32_t x, y, width, height, canvas_width, canvas_height;
};
#define DESK_OPEN_MODAL 2u /* generation names a live same-process parent. */
enum desk_open_result { DESK_OPEN_OK, DESK_OPEN_INVALID, DESK_OPEN_CAPACITY, DESK_OPEN_MEMORY };
enum desk_packet_type {
    DESK_OPEN = 1, DESK_CONFIGURE, DESK_COMMIT, DESK_RELEASE,
    DESK_CLOSE, DESK_TEXT, DESK_FOCUS, DESK_SCROLL, DESK_POINTER,
    DESK_KEY, DESK_CLOSE_REQUEST, DESK_CANCEL_CLOSE, DESK_TITLE, DESK_LAUNCH,
    DESK_PREFERENCES_SET, DESK_PREFERENCES,
    DESK_CLIPBOARD_SET, DESK_CLIPBOARD_GET, DESK_CLIPBOARD_ACK, DESK_CLIPBOARD_DATA, DESK_MENU_SET, DESK_MENU_ACTION, DESK_NOTIFY, DESK_NOTIFY_ACK, DESK_CONTEXT, DESK_BRIGHTNESS, DESK_AUDIO, DESK_RESIZE_REFUSED, DESK_OPEN_REPLY, DESK_CLOSE_ACK, DESK_APP_SERVICE, DESK_OPEN_DOCUMENT, DESK_OPEN_DOCUMENT_REPLY, DESK_DISPLAY, DESK_DISPLAY_STATE, DESK_WALLPAPER_REMOVE, DESK_WALLPAPER_RESULT, DESK_OUTPUT_VIEW,
    DESK_TEXT_DROP, DESK_WINDOW_REQUEST, DESK_WINDOW_STATE
};
/* Desktop-issued release serial. width is the total UTF-8 byte length,
 * height the byte offset. A zero width is the destination's completion
 * reply. value is the selected action, or zero for a refused drop. */
#define DESK_DROP_TEXT_BYTES 4096u
#define DESK_DROP_COPY 1u
#define DESK_DROP_MOVE 2u
/* REMOVE carries the slot in value, a nonzero serial and the displayed file's
 * desk_wallpaper_file in text. RESULT echoes the serial or uses zero for a gallery
 * update, with value=desk_wallpaper_result and width=the invalidated slot mask. */
enum desk_wallpaper_result { DESK_WALLPAPER_REMOVED, DESK_WALLPAPER_BUSY,
    DESK_WALLPAPER_CHANGED, DESK_WALLPAPER_SAVE_FAILED, DESK_WALLPAPER_REMOVE_FAILED };
enum desk_display_operation { DESK_DISPLAY_QUERY, DESK_DISPLAY_APPLY, DESK_DISPLAY_KEEP, DESK_DISPLAY_REVERT };
enum desk_display_result { DESK_DISPLAY_OK, DESK_DISPLAY_UNSUPPORTED, DESK_DISPLAY_INVALID, DESK_DISPLAY_BUSY, DESK_DISPLAY_FAILED };
#define DESK_DISPLAY_CAP_MODE_SET 1u
#define DESK_DISPLAY_CAP_SCALE 2u
#define DESK_DISPLAY_CAP_FRACTIONAL_SCALE 4u
#define DESK_DISPLAY_IDLE 0u
#define DESK_DISPLAY_TRIAL 1u
#define DESK_DISPLAY_MODES 7u
struct desk_display_mode { uint32_t width,height; };
struct desk_display_state {
    uint32_t width,height,scale,capabilities,phase,remaining_seconds,mode_count;
    struct desk_display_mode modes[DESK_DISPLAY_MODES];
};
_Static_assert(sizeof(struct desk_display_state)==84,"display state wire layout");
/* DISPLAY requests use nonzero serial, value=operation. APPLY carries requested
 * physical width/height and x=scale (1, 2, or a fractional percentage);
 * KEEP/REVERT carry trial token in
 * generation. DISPLAY_STATE echoes serial (zero for unsolicited updates),
 * generation=trial token, value=result and text=actual desk_display_state.
 * Mode candidates and capability bits are authoritative, not synthetic.
 * Trials are compositor-owned and revert after 15 seconds unless kept. */
#define DESK_SERVICE_OPEN_DOCUMENT 1u
enum desk_application { DESK_APP_FILES=1, DESK_APP_TEXT, DESK_APP_CALCULATOR,
    DESK_APP_SYSTEM, DESK_APP_SETTINGS, DESK_APP_TERMINAL, DESK_APP_PREVIEW, DESK_APP_HELP, DESK_APP_CLOCK, DESK_APP_SKETCH, DESK_APP_NETWORK, DESK_APP_FIND, DESK_APP_PROFILES, DESK_APP_PACKAGES, DESK_APP_COUNT=14 };
#define DESK_POINTER_LEFT 1u
#define DESK_POINTER_PRESS (1u << 8)
#define DESK_POINTER_CANCEL (1u << 9)
#define DESK_POINTER_HOVER (1u << 10)
#define DESK_LAUNCH_TERMINAL 1u /* LAUNCH and OPEN_REPLY surface tag. */
struct desk_packet {
    uint32_t version, size, type, reserved;
    uint64_t serial, generation, surface;
    uint32_t width, height;
    int32_t x, y;
    uint32_t value, reserved2;
    uint64_t input_serial,window;
    char text[88];
};
_Static_assert(sizeof(struct desk_packet) == 168, "desktop wire layout");
/* LAUNCH.value names a built-in application, or zero for an explicit bundle
 * directory. The server validates the full bundle path and resolves its ELF.
 * LAUNCH.surface=DESK_LAUNCH_TERMINAL submits a bundle from a Terminal
 * descendant. OPEN_REPLY with that tag acknowledges queue admission.
 * APP_SERVICE.value advertises OPEN_DOCUMENT on a non-dialog Text/Preview window.
 * OPEN_DOCUMENT (server only) is an absolute path assembled with serial=offset,
 * height=bytes, width=final, input_serial=nonzero request identity, maximum160
 * bytes including NUL. One request per service window. REPLY.serial echoes the
 * request; value0 accepted,1 refused (server may launch another instance).
 * Acceptance owns a copied intent, not successful file I/O. No duplicate launch
 * after an unacknowledged timeout; report uncertainty and let the user retry.
 * OPEN_MODAL is valid only with OPEN_CONNECTION. OPEN.generation names a live
 * parent in that process. One dialog per parent. State-aware windows
 * support a second dialog level.
 * Other OPEN generations must be zero. A modal child redirects parent activation
 * and input, while sibling documents and other apps remain usable.
 * OPEN.value=DESK_OPEN_CONNECTION opts into acknowledged window lifetime.
 * IDs increase strictly within the authenticated process connection, including
 * refused requests. Only one OPEN may be outstanding. OPEN_REPLY echoes window
 * and value=desk_open_result, before CONFIGURE on success. Legacy OPEN.value=0
 * retains ID1 and process-exit cleanup. CLOSE in connection mode requests final
 * retirement; the server sends any RELEASE before CLOSE_ACK, then forgets the
 * window. Client disposal waits for both. Server-originated CLOSE requires the
 * same client retirement handshake. Process/server death is connection-wide.
 * Every packet carries a nonzero window ID; PID transport ownership does not
 * substitute for window identity. A stream surface binds to its first committed
 * window for its lifetime. RELEASE must match that window as well as its serial.
 * COMMIT publishes the entire surface and seals it against writes/destruction.
 * RELEASE.value=0 acknowledges a private snapshot, not scanout completion.
 * RELEASE_RETRY releases the seal without publishing; retain app state and
 * redraw after a bounded delay. It does not acknowledge input_serial.
 * RESIZE_REFUSED carries the failed CONFIGURE generation and retained canvas
 * width/height. The server may restore the last published geometry with a fresh
 * generation; stale refusals cannot undo a later resize.
 * CONFIGURE width/height and pointer coordinates are logical; CONFIGURE.value
 * is density 1 or 2 (zero means legacy 1). COMMIT.value echoes density and
 * its surface is physical width*density by height*density.
 * CONFIGURE generations prevent an old-sized frame replacing a newer resize.
 * SCROLL uses signed x/y viewport-pixel deltas (positive right/down); only the
 * server may send it, targeting the window under the pointer without focus change.
 * POINTER uses signed content-local x/y (possibly outside the window), the
 * configured generation, and value bits above. PRESS preserves the initial
 * grab position; held motion may coalesce, release/cancel may not. A content
 * press captures through release; focus/resize/device cancellation ends capture.
 * CONTEXT is server-originated: generation guards the current surface, x/y
 * are content coordinates, value=0 for secondary/Control-click or 1 for a
 * keyboard request (the client chooses its focused control anchor).
 * POINTER_HOVER is unpressed motion; it may coalesce, never with a release.
 * TEXT carries one decoded byte for legacy study clients.
 * Its optional input_serial is echoed cumulatively in COMMIT after processing
 * that input. It acknowledges application state, not physical display scanout.
 * KEY stores a srv_key_event in text, FOCUS.value is 0/1. CLOSE_REQUEST asks
 * an app to close; it may show an unsaved dialog and send CANCEL_CLOSE to veto.
 * CLOSE remains final client retirement or server-forced shutdown. TITLE is a
 * client-originated NUL-terminated title in text. LAUNCH is a whitelisted app
 * request: value=application, serial=path offset, height=chunk bytes, width=final.
 * Up to 160 bytes including the final NUL, assembled per client. Offset zero
 * starts/replaces a request; nothing launches until a valid final chunk.
 * BRIGHTNESS: client serial identifies a request; value=0 query or 5..100 set.
 * Only focused Settings may set. Server echoes serial and returns value=0..100
 * or UINT32_MAX unavailable/error. Replies are retried; requests do not persist.
 * AUDIO: serial identifies request, value=SRV_AUDIO_* operation, width=argument.
 * Only focused Settings may mutate audio; any registered client may query.
 * Reply echoes serial, value=0 accepted or 1 rejected, text=srv_audio_status.
 * Acceptance queues work; query state/pending to observe completion. No PCM or
 * codec commands are accepted from an application through this protocol.
 * PREFERENCES_SET: value=DESK_PREF_* field mask, text=desk_preferences.
 * Only focused Settings may update. PREFERENCES broadcasts the complete value
 * in text, value=persistence status, serial=revision, including new windows.
 * CLIPBOARD_SET/DATA: serial=request, generation=byte offset, width=total,
 * height=chunk bytes, value=final (DATA may use 2 for cancellation). SET is
 * committed only after a complete transfer; interrupted copies retain the old
 * clipboard. GET carries serial=request. ACK value=0 success, 1 failure.
 * Only a focused window may begin copy/paste. No data is exposed on partial
 * paste, and a clipboard revision change cancels an in-flight paste.
 * A GET with value bit DESK_CLIPBOARD_FORMATS accepts a multi-format
 * snapshot. Its SET and DATA chunks all carry this bit in addition to
 * the final bit. Unflagged GETs return only the plain-text prefix.
 * MENU_SET publishes one desk_menu_item per packet: serial=revision,
 * generation=item index, width=total items (0..32), value=final (0/1).
 * Index zero starts a replacement; the old snapshot remains until the entire
 * validated new snapshot arrives. A zero-item final packet clears it.
 * MENU_ACTION: serial=snapshot revision, value=action ID. Server-originated,
 * focused app only. Clients reject stale revisions or disabled/unknown IDs.
 * NOTIFY: serial=nonzero per-client increasing request, value=tone (0..2),
 * text=desk_notification (32-byte title,56-byte message; NUL-terminated UTF-8).
 * Other payload fields are zero. Only registered session clients may send;
 * server supplies app identity. Duplicate requests do not create new records.
 * NOTIFY_ACK: serial=request, value=0 accepted / 1 rejected. Acceptance does not
 * imply the user has read it. History is bounded and session-local. */
#endif
