/* Actual decoder, synthetic HID reports and deterministic repeat clock. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SRVROS_KEYBOARD_HOST_TEST
#include "../kernel/src/arch/x86_64/keyboard.c"
static uint64_t now;
static bool foreground,console_signals=true;
bool console_input_signals_enabled(void) { return console_signals; }
static unsigned signals,event_wakes;
uint64_t timer_monotonic_us(void) { return now; }
void scheduler_wake_all(struct scheduler_wait_queue *q) { (void)q; }
void process_file_poll_wake(void) { event_wakes++; }
bool console_flush_signals(void) { return true; }
unsigned console_input_signal(unsigned char c) {return console_signals && c==3?SRV_SIGNAL_INT:0;}
bool process_interrupt_foreground(uint64_t signal) { assert(signal == SRV_SIGNAL_INT); signals++; return foreground; }
static void report(struct keyboard_hid_state *state, uint8_t mods, uint8_t key) {
    uint8_t bytes[8] = {mods, 0, key};
    keyboard_inject_hid_report(bytes, state);
}
static void expect(const char *s) {
    char c;
    while (*s) { assert(keyboard_try_read_char(&c)); assert(c == *s++); }
    assert(!keyboard_try_read_char(&c));
}
static void tap(struct keyboard_hid_state *s, uint8_t mods, uint8_t key) {
    report(s, mods, key); report(s, 0, 0);
}
static struct srv_key_event take(void) {
    struct srv_key_event e; assert(keyboard_read_event(&e));
    assert(e.abi_version==SRV_KEY_EVENT_VERSION && e.struct_size==sizeof(e));
    return e;
}
static void structured(void) {
    struct keyboard_hid_state s={0}; struct srv_key_event e;
    keyboard_set_event_mode(true);
    assert(!keyboard_events_pending());unsigned wake_before=event_wakes;
    foreground=true; unsigned before=signals;
    report(&s,1,6); /* Ctrl-C is an event, never a process signal. */
    assert(keyboard_events_pending() && event_wakes>wake_before);
    e=take(); assert(e.usage==0xe0 && (e.flags&SRV_KEY_DOWN_EVENT));
    e=take(); assert(e.usage==6 && e.codepoint=='c' && (e.modifiers&SRV_KEY_CTRL));
    assert(signals==before); expect("");assert(!keyboard_events_pending());
    report(&s,0,0); e=take(); assert(e.usage==0xe0 && !e.flags);
    e=take(); assert(e.usage==6 && !e.codepoint && !e.flags);
    report(&s,2,SRV_KEY_LEFT); take();
    e=take(); assert(e.usage==SRV_KEY_LEFT && !e.codepoint && (e.modifiers&SRV_KEY_SHIFT));
    now=6000000; keyboard_repeat_hid(&s,now);
    e=take(); assert(e.usage==SRV_KEY_LEFT && (e.flags&SRV_KEY_REPEAT));
    report(&s,0,0); take(); take();
    for(unsigned key=SRV_KEY_F5;key<=SRV_KEY_F6;key++) {
        report(&s,0,key);e=take();assert(e.usage==key && e.flags==SRV_KEY_DOWN_EVENT);
        keyboard_repeat_hid(&s,now+499999);assert(!keyboard_events_pending());
        keyboard_repeat_hid(&s,now+500000);e=take();assert(e.usage==key && (e.flags&SRV_KEY_REPEAT));
        report(&s,0,0);e=take();assert(e.usage==key && !e.flags);
        keyboard_repeat_hid(&s,now+1000000);assert(!keyboard_events_pending());
    }
    tap(&s,0,0x39); e=take(); assert(e.modifiers&SRV_KEY_CAPS); take();
    tap(&s,0,4); e=take(); assert(e.codepoint=='A'); take();
    report(&s,0,4); take();
    report(&s,0,1); e=take(); assert(e.flags==SRV_KEY_CANCEL);
    report(&s,0,0); take();
    /* An overflowing queue always exposes cancellation before newer events. */
    for (int i=0;i<65;i++) tap(&s,0,4);
    e=take(); assert(e.flags==SRV_KEY_CANCEL);
    while (keyboard_read_event(&e)) {}
    report(&s,0,4); take();
    keyboard_set_event_mode(false);
    keyboard_repeat_hid(&s,now+1000000); expect(""); /* No held-key replay into console. */
    report(&s,0,0); tap(&s,0,4); expect("A");
    assert(!keyboard_read_event(&e));
    /* PS/2 maps to the same usage/modifier contract. */
    keyboard_set_event_mode(true);
    keyboard_decode_scancode(0x1d); e=take(); assert(e.usage==0xe0);
    keyboard_decode_scancode(0x2e); e=take(); assert(e.usage==6 && e.codepoint=='c');
    assert(e.modifiers&SRV_KEY_CTRL); assert(signals==before);
    keyboard_decode_scancode(0xae); e=take(); assert(e.usage==6 && !e.flags);
    keyboard_decode_scancode(0x9d); take();
    keyboard_decode_scancode(0xe0); keyboard_decode_scancode(0x4b);
    e=take(); assert(e.usage==SRV_KEY_LEFT && e.flags==SRV_KEY_DOWN_EVENT);
    keyboard_decode_scancode(0xe0); keyboard_decode_scancode(0xcb); take();
    keyboard_decode_scancode(0x2a); take(); keyboard_decode_scancode(0x1e);
    e=take(); assert(e.codepoint=='A');
    keyboard_decode_scancode(0x1e); e=take(); assert(e.flags&SRV_KEY_REPEAT);
    keyboard_set_event_mode(false); expect(""); foreground=false;
}
static void normalized(void) {
    struct keyboard_usage_state state={0},other={0};
    keyboard_set_event_mode(true);
    keyboard_inject_usage(0xe1,true,&state);
    struct srv_key_event e=take(); assert(e.usage==0xe1 && (e.modifiers&SRV_KEY_SHIFT));
    for(unsigned usage=4;usage<14;usage++) {
        keyboard_inject_usage((uint8_t)usage,true,&state);
        e=take(); assert(e.usage==usage && e.codepoint=='A'+usage-4);
    }
    keyboard_inject_usage(4,true,&state); assert(!keyboard_events_pending());
    keyboard_inject_usage(0xe5,true,&state);take();
    keyboard_inject_usage(0xe1,false,&state);e=take();assert(e.modifiers&SRV_KEY_SHIFT);
    keyboard_repeat_usage(&state,now+500001);e=take();assert(e.usage==13 && e.codepoint=='J' && (e.flags&SRV_KEY_REPEAT));
    keyboard_inject_usage(0x39,true,&state);e=take();assert(e.modifiers&SRV_KEY_CAPS);
    keyboard_inject_usage(0x39,true,&state);assert(!keyboard_events_pending());
    keyboard_inject_usage(0x39,false,&state);take();
    keyboard_inject_usage(0xe5,false,&state);take();
    keyboard_inject_usage(14,true,&state);e=take();assert(e.codepoint=='K');
    keyboard_inject_usage(4,true,&other);e=take();assert(e.codepoint=='a');
    keyboard_release_usage(&state);
    unsigned releases=0;
    while(keyboard_read_event(&e)) { assert(!(e.flags&SRV_KEY_DOWN_EVENT));releases++; }
    assert(releases==11 && !state.repeat_usage && (other.pressed[0]&(1u<<4)));
    keyboard_repeat_usage(&state,now+900000);assert(!keyboard_events_pending());
    keyboard_release_usage(&other);take();
    keyboard_set_event_mode(false);
    keyboard_inject_usage(0xe0,true,&other);keyboard_inject_usage(6,true,&other);expect("\3");
    unsigned before=signals;keyboard_repeat_usage(&other,now+900000);assert(signals==before);expect("");
    keyboard_release_usage(&other);
    keyboard_inject_usage(4,true,&other);expect("a");
    keyboard_set_event_mode(true);keyboard_repeat_usage(&other,now+900000);assert(!keyboard_events_pending());
    keyboard_release_usage(&other);take();keyboard_set_event_mode(false);
}
int main(void) {
    struct keyboard_hid_state a = {0}, b = {0};
    char enter;
    tap(&a,0,0x28);
    assert(keyboard_take_raw(&enter) && enter=='\r');
    keyboard_decode_scancode(0x1c);
    assert(keyboard_take_raw(&enter) && enter=='\r');
    tap(&a,0,0x28); expect("\n");
    tap(&a,0,4); tap(&a,2,4); tap(&a,0x20,0x1d); expect("aAZ");
    report(&a,0,0x39); report(&a,0,0x39); report(&a,0,0);
    tap(&a,0,4); tap(&a,2,4); tap(&a,0,0x1e); tap(&a,2,0x1e); expect("Aa1!");
    tap(&b,0,4); expect("a"); /* Independent keyboards. */
    tap(&a,0,0x39); tap(&a,0,4); expect("a");
    now=100; report(&a,0,4); report(&a,0,4); expect("a");
    keyboard_repeat_hid(&a,500099); expect("");
    keyboard_repeat_hid(&a,500100); expect("a");
    keyboard_repeat_hid(&a,900000); expect("a"); /* No catch-up burst. */
    report(&a,0x22,4); report(&a,0x20,4); /* Release only left Shift. */
    keyboard_repeat_hid(&a,940000); expect("A");
    report(&a,0,0); keyboard_repeat_hid(&a,2000000); expect("");
    uint8_t duplicate[8]={0,0,4,4}; keyboard_inject_hid_report(duplicate,&a); expect("a");
    report(&a,0,1); keyboard_repeat_hid(&a,4000000); expect("");
    report(&a,0,0); tap(&a,0,4); expect("a");
    tap(&a,2,0x2b); tap(&a,0,0x50); tap(&a,0,0x4c); expect("\x1b[Z\x1b[D\x1b[3~");
    tap(&a,1,4); expect("\1");
    foreground=true; report(&a,1,6); expect(""); assert(signals==1);
    keyboard_repeat_hid(&a,5000000); assert(signals==1); expect("");
    report(&a,0,0); console_signals=false;tap(&a,0x10,6);expect("\3");assert(signals==1);
    keyboard_decode_scancode(0x1d);keyboard_decode_scancode(0x2e);keyboard_decode_scancode(0xae);keyboard_decode_scancode(0x9d);
    expect("\3");assert(signals==1);
    console_signals=true;foreground=false;tap(&a,0x10,6); expect("\3");
    structured();
    normalized();
    puts("keyboard-host: PASS console and structured HID/PS2 events, modifiers, release/repeat, Ctrl-C isolation, overflow/cancel, mode cleanup");
}
