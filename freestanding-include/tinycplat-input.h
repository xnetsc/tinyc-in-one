/* tinycplat-input.h - input basics of the platform library
 * for cpu-only (flat) targets: raw key events and console-grade
 * character input, the "in" direction that pairs with the
 * display surface's "out" (tinycplat-display.h).
 *
 * Three front-ends feed one decode core:
 *
 *   - the PS/2 keyboard behind an Intel 8042 controller
 *     (x86_64: ports 0x60/0x64, IRQ1);
 *   - the PS/2 keyboard behind an ARM PrimeCell PL050 KMI
 *     (aarch64: memory-mapped registers, board-wired IRQ);
 *   - the serial console itself (the architecture's console
 *     UART read as an input line).
 *
 * The two PS/2 front-ends speak the same protocol - the
 * decoder below consumes scancode set 1, and each init
 * arranges for set 1 on the wire the host sees, in the way
 * its controller offers: the 8042 init switches the
 * controller's set-2 -> set-1 translation on (the classic
 * PC arrangement; the keyboard itself stays in set 2),
 * while the PL050 has no translator, so its init commands
 * the keyboard itself into set 1 (the 0xF0 command through
 * the data register).  A single set-1 decoder serves both,
 * and the controller difference is absorbed in the
 * layer-1 front-end functions.
 * The serial front-end has no keys at all: its bytes are
 * console bytes, delivered as make-only events whose key is
 * the byte itself.
 *
 * Which front-end a machine actually has is a machine fact,
 * not a preference: qemu's riscv64 virt machine has no PS/2
 * controller anywhere, so the serial line is its console
 * input path.  qemu's aarch64 virt machine is in the same
 * position - its device tree carries no KMI node and the
 * PL050 cannot be added from the command line (sysbus
 * devices are not user-creatable unless they opt in, and
 * the PL050 does not) - so on that machine the PL050 probe
 * fails and the AUTO backend resolves to the serial line.
 * On a board that wires a PL050 (the vexpress wiring is the
 * reference: KMI0 at 0x1C060000, GIC interrupt id 44) the
 * probe succeeds and the same AUTO open uses the keyboard.
 * The live backend is recorded in the shared state and the
 * caller reads it there; nothing pretends a keyboard exists
 * where the machine has none.
 *
 * Layering, as everywhere in the platform library:
 *
 *   Layer 1 is the complete C translation of the device
 *   operations: the 8042 ports and command byte, the PL050
 *   registers, the UART interrupt masks, the scancode
 *   decoder and the US-layout character map.  Flexibility
 *   lives here.
 *
 *   Layer 2 integrates the flows on top of layer 1 only:
 *   open the input surface on a chosen or probed backend,
 *   poll it, switch it to interrupt delivery, read decoded
 *   events and characters back out.  It takes its defaults
 *   from an options struct, keeps no state of its own - the
 *   one shared state object below is the whole of it - and
 *   never overwrites a value the user set through layer 1
 *   (a moved device base, a preset interrupt number).
 *
 * Delivery comes in the two shapes the rest of the library
 * uses: polling (the caller drains the hardware through
 * tinycplat_input_poll) and interrupt delivery through the
 * tinycplat.h registration machinery (the surface registers
 * its own handler for its line; the handler drains the
 * hardware into the same queues the poll path fills).
 * Either way the consumer reads the same two queues: whole
 * key events, and the decoded character stream.
 *
 * Scope of this surface: raw key events (press / release,
 * modifier snapshot) and console-grade characters with a US
 * layout.  It does not drive the keyboard LEDs (the lock
 * state is tracked in software; a layer-1 user can send the
 * LED command through the front-end write), it does not
 * translate layouts other than US, and USB HID is not here
 * at all - an xHCI stack is a project of its own, not a
 * front-end of this surface.
 */
#ifndef TINYCPLAT_INPUT_H
#define TINYCPLAT_INPUT_H

#include "tinycplat.h"

/* ------------------------------------------------------------------ */
/* Backends, results, state flags                                      */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_INPUT_BE_AUTO   0 /* resolve by architecture + probe */
#define TINYCPLAT_INPUT_BE_8042   1 /* PS/2 behind an 8042 (x86_64)    */
#define TINYCPLAT_INPUT_BE_PL050  2 /* PS/2 behind a PL050 KMI (aarch64) */
#define TINYCPLAT_INPUT_BE_SERIAL 3 /* the console UART as input line  */

#define TINYCPLAT_INPUT_OK        0
#define TINYCPLAT_INPUT_ENODEV   (-1) /* requested backend not present */
#define TINYCPLAT_INPUT_EINVAL   (-2) /* backend meaningless here      */

#define TINYCPLAT_INPUT_F_OPEN    0x01 /* surface open                */
#define TINYCPLAT_INPUT_F_IRQ     0x02 /* interrupt delivery armed    */

/* ------------------------------------------------------------------ */
/* Key events                                                          */
/* ------------------------------------------------------------------ */

/* Key identity.  A key that carries an unshifted US character
 * is named by that character ('a', '1', '-', ' ', '\t',
 * '\b', '\r', 0x1B for Escape); the rest take the named
 * codes at 0x100 and up.  Keypad digit keys are resolved at
 * decode time: with Num Lock on they arrive as the digit
 * characters, with it off as the navigation keys printed on
 * them (keypad 5, which has no second legend, arrives as
 * TINYCPLAT_KEY_NONE). */
#define TINYCPLAT_KEY_NONE       0
#define TINYCPLAT_KEY_ESC        0x1B
#define TINYCPLAT_KEY_F1         0x100
#define TINYCPLAT_KEY_F2         0x101
#define TINYCPLAT_KEY_F3         0x102
#define TINYCPLAT_KEY_F4         0x103
#define TINYCPLAT_KEY_F5         0x104
#define TINYCPLAT_KEY_F6         0x105
#define TINYCPLAT_KEY_F7         0x106
#define TINYCPLAT_KEY_F8         0x107
#define TINYCPLAT_KEY_F9         0x108
#define TINYCPLAT_KEY_F10        0x109
#define TINYCPLAT_KEY_F11        0x10A
#define TINYCPLAT_KEY_F12        0x10B
#define TINYCPLAT_KEY_LSHIFT     0x110
#define TINYCPLAT_KEY_RSHIFT     0x111
#define TINYCPLAT_KEY_LCTRL      0x112
#define TINYCPLAT_KEY_RCTRL      0x113
#define TINYCPLAT_KEY_LALT       0x114
#define TINYCPLAT_KEY_RALT       0x115
#define TINYCPLAT_KEY_CAPSLOCK   0x116
#define TINYCPLAT_KEY_NUMLOCK    0x117
#define TINYCPLAT_KEY_SCROLLLOCK 0x118
#define TINYCPLAT_KEY_UP         0x120
#define TINYCPLAT_KEY_DOWN       0x121
#define TINYCPLAT_KEY_LEFT       0x122
#define TINYCPLAT_KEY_RIGHT      0x123
#define TINYCPLAT_KEY_HOME       0x124
#define TINYCPLAT_KEY_END        0x125
#define TINYCPLAT_KEY_PGUP       0x126
#define TINYCPLAT_KEY_PGDN       0x127
#define TINYCPLAT_KEY_INSERT     0x128
#define TINYCPLAT_KEY_DELETE     0x129
#define TINYCPLAT_KEY_PAUSE      0x12A
#define TINYCPLAT_KEY_PRINTSCREEN 0x12B
#define TINYCPLAT_KEY_LWIN       0x12C
#define TINYCPLAT_KEY_RWIN       0x12D
#define TINYCPLAT_KEY_MENU       0x12E
#define TINYCPLAT_KEY_KP_ENTER   0x130
#define TINYCPLAT_KEY_KP_SLASH   0x131

/* Modifier snapshot bits (state after the event applied). */
#define TINYCPLAT_MOD_LSHIFT 0x01
#define TINYCPLAT_MOD_RSHIFT 0x02
#define TINYCPLAT_MOD_LCTRL  0x04
#define TINYCPLAT_MOD_RCTRL  0x08
#define TINYCPLAT_MOD_LALT   0x10
#define TINYCPLAT_MOD_RALT   0x20
#define TINYCPLAT_MOD_CAPS   0x40 /* Caps Lock toggled on  */
#define TINYCPLAT_MOD_NUM    0x80 /* Num Lock toggled on   */
#define TINYCPLAT_MOD_SHIFT  (TINYCPLAT_MOD_LSHIFT | TINYCPLAT_MOD_RSHIFT)
#define TINYCPLAT_MOD_CTRL   (TINYCPLAT_MOD_LCTRL | TINYCPLAT_MOD_RCTRL)
#define TINYCPLAT_MOD_ALT    (TINYCPLAT_MOD_LALT | TINYCPLAT_MOD_RALT)

struct tinycplat_key_event {
    uint16_t key;     /* TINYCPLAT_KEY_* / unshifted character */
    uint8_t  mods;    /* modifier snapshot after this event  */
    uint8_t  pressed; /* 1 = press (make), 0 = release (break) */
    int      ch;      /* decoded character of a press under the
                         snapshot modifiers, 0 when the key makes
                         no character; always 0 on a release.
                         The serial backend fills it with the
                         byte itself. */
};

/* User key callback: invoked from the drain - in interrupt
 * context when delivery is by interrupt, in the caller's
 * context from tinycplat_input_poll otherwise. */
typedef void (*tinycplat_key_handler)(const struct tinycplat_key_event *ev,
                                      void *ctx);

/* ------------------------------------------------------------------ */
/* The one shared input state object                                   */
/* ------------------------------------------------------------------ */

#define TINYCPLAT_INPUT_EVQ 64  /* queued key events  */
#define TINYCPLAT_INPUT_CHQ 128 /* queued characters  */

struct tinycplat_input_state {
    unsigned flags;             /* TINYCPLAT_INPUT_F_* */
    int backend;                /* live backend (BE_*), 0 before open */
    unsigned long kbd_base;     /* PL050 register base; 0 = the arch
                                   default (vexpress KMI0 0x1C060000).
                                   Layer 1 may move it before open. */
    int irq;                    /* interrupt number in use; 0 =
                                   not set, and arming then fills
                                   the backend default: IRQ1 (8042),
                                   GIC id 44 (PL050, the vexpress
                                   wiring), or the console UART's
                                   number (serial).  A preset value
                                   is honoured, never overwritten. */
    /* decoder state (layer 1 writes, all public) */
    unsigned mods;              /* live modifier snapshot */
    unsigned dec_state;         /* 0 plain, 1 after 0xE0, 2 in 0xE1 seq */
    unsigned dec_step;          /* position inside the 0xE1 sequence */
    /* queues: monotonic head/tail counters, index by masking */
    struct tinycplat_key_event evq[TINYCPLAT_INPUT_EVQ];
    unsigned ev_head, ev_tail;
    uint8_t chq[TINYCPLAT_INPUT_CHQ];
    unsigned ch_head, ch_tail;
    /* accounting */
    unsigned long bytes_in;     /* raw bytes the drain consumed */
    unsigned long events_in;    /* events the decoder produced */
    unsigned long ev_dropped;   /* events lost to a full queue */
    unsigned long replies;      /* non-key bytes (ACKs, BAT, resends) */
    /* user callback (layer 2 records, the drain invokes) */
    tinycplat_key_handler on_key;
    void *on_key_ctx;
};

extern struct tinycplat_input_state tinycplat_input_state;
struct tinycplat_input_state *tinycplat_input_get_state(void);

/* Commands to the PS/2 keyboard device itself, and its
 * reply bytes - the protocol both PS/2 front-ends speak
 * (through the 8042 data port, or the PL050 data register). */
#define TINYCPLAT_KBD_CMD_SET_LEDS    0xED
#define TINYCPLAT_KBD_CMD_SET_SCANSET 0xF0
#define TINYCPLAT_KBD_CMD_ENABLE      0xF4
#define TINYCPLAT_KBD_CMD_DISABLE     0xF5
#define TINYCPLAT_KBD_CMD_RESET       0xFF
#define TINYCPLAT_KBD_ACK             0xFA
#define TINYCPLAT_KBD_BAT_OK          0xAA

/* ------------------------------------------------------------------ */
/* Layer 1: front-end device operations                                */
/* ------------------------------------------------------------------ */

/* The generic byte source / sink the drain runs on; it
 * dispatches on the backend in the shared state.  hw_read
 * returns the next raw byte or -1 when the front-end has
 * none (a mouse byte behind the 8042 is consumed and
 * counted as a reply, never delivered as keyboard data).
 * hw_write sends a byte to the keyboard device; on the
 * serial backend there is no device to write to and the
 * call does nothing. */
int  tinycplat_input_hw_read(void);
void tinycplat_input_hw_write(uint8_t byte);

/* Enable / disable the front-end's own interrupt output
 * (the 8042 command byte's keyboard-interrupt bit, the
 * PL050 control register's receive-interrupt bit, the
 * UART's receive mask).  The controller-side line is
 * tinycplat_irq_line_enable's business, not this call's. */
void tinycplat_input_hw_irq(int on);

#if defined(TINYCPLAT_ARCH_X86_64)
/* 8042 keyboard controller (ports in the classic map). */
#define TINYCPLAT_PS2_DATA        0x60
#define TINYCPLAT_PS2_STATUS      0x64 /* read  */
#define TINYCPLAT_PS2_CMD         0x64 /* write */
/* status register bits */
#define TINYCPLAT_PS2_ST_OBF      0x01 /* output buffer full (a byte waits) */
#define TINYCPLAT_PS2_ST_IBF      0x02 /* input buffer full (wait to write) */
#define TINYCPLAT_PS2_ST_AUX      0x20 /* waiting byte is the mouse's */
/* controller commands (to TINYCPLAT_PS2_CMD) */
#define TINYCPLAT_PS2_CMD_READ_MODE  0x20 /* then read the mode byte */
#define TINYCPLAT_PS2_CMD_WRITE_MODE 0x60 /* then write the mode byte */
#define TINYCPLAT_PS2_CMD_DISABLE_KBD 0xAD
#define TINYCPLAT_PS2_CMD_ENABLE_KBD  0xAE
/* mode (command) byte bits */
#define TINYCPLAT_PS2_MODE_KBD_INT   0x01
#define TINYCPLAT_PS2_MODE_DISABLE_KBD 0x10
#define TINYCPLAT_PS2_MODE_XLATE     0x40 /* set-2 -> set-1 translation */

uint8_t tinycplat_ps2_status(void);
uint8_t tinycplat_ps2_data_read(void);
void    tinycplat_ps2_data_write(uint8_t v);
void    tinycplat_ps2_cmd_write(uint8_t v);
uint8_t tinycplat_ps2_mode_read(void);   /* via CMD_READ_MODE */
void    tinycplat_ps2_mode_write(uint8_t v);
/* Full controller init: drain pending output, take the
 * mode byte over (keyboard interrupt on, translation on -
 * the decoder speaks set 1 - keyboard port enabled, the
 * rest of the byte preserved), enable the keyboard port
 * and tell the keyboard to scan (0xF4, its ACK drained).
 * Returns the mode byte now in effect. */
uint8_t tinycplat_ps2_init_raw(void);
#endif /* x86_64 */

#if defined(TINYCPLAT_ARCH_AARCH64)
/* PL050 KMI registers (byte offsets from state.kbd_base). */
#define TINYCPLAT_KMI_CR          0x00
#define TINYCPLAT_KMI_STAT        0x04
#define TINYCPLAT_KMI_DATA        0x08
#define TINYCPLAT_KMI_CLKDIV      0x0C
#define TINYCPLAT_KMI_IR          0x10
/* control register: the receive-interrupt enable.  (The
 * register's enable bit is not implemented by the emulated
 * device and is left as found; this surface only ever
 * read-modify-writes the interrupt bit.) */
#define TINYCPLAT_KMI_CR_RXINTEN  0x10
/* status register bits */
#define TINYCPLAT_KMI_ST_TXEMPTY  0x40
#define TINYCPLAT_KMI_ST_RXFULL   0x10 /* a received byte waits */
/* interrupt register bits */
#define TINYCPLAT_KMI_IR_RX       0x01
#define TINYCPLAT_KMI_IR_TX       0x02
/* PrimeCell identification (word-spaced at 0xFE0..): the
 * PL050 answers PID 0x50/0x10/0x04/0x00, CID 0x0D/0xF0/
 * 0x05/0xB1.  present() checks all eight words. */
uint32_t tinycplat_kmi_read(unsigned reg);
void     tinycplat_kmi_write(unsigned reg, uint32_t v);
int      tinycplat_kmi_present(void);
/* Controller init: receive interrupt off, pending bytes
 * drained, the keyboard commanded into scancode set 1
 * (0xF0, 0x01 - the KMI path has no translator) and told
 * to scan (0xF4), the command ACKs drained.  Returns 0,
 * or TINYCPLAT_INPUT_ENODEV when the identification does
 * not answer. */
int      tinycplat_kmi_init_raw(void);
#endif /* aarch64 */

/* The serial front-end's device-side interrupt control,
 * on the console UART of tinycplat.h: the 16550 interrupt
 * enable register's received-data bit (x86_64 / riscv64)
 * or the PL011 interrupt mask's receive + timeout bits
 * with the receive trigger level at its lowest (aarch64).
 * Layer 1 of the serial backend; the UART's data path
 * itself is tinycplat_serial_getc / putc. */
void tinycplat_input_serial_irq_hw(int on);

/* ------------------------------------------------------------------ */
/* Layer 1: the set-1 decoder and the US character map                 */
/* ------------------------------------------------------------------ */

/* Reset the decoder (modifier snapshot, prefix state) in
 * the shared state.  The queues are layer 2's and are not
 * touched here. */
void tinycplat_input_decode_reset(void);

/* Feed one raw byte (set 1, as the front-ends deliver).
 * Returns 1 and fills *ev when the byte completes a key
 * event; returns 0 for prefix bytes, for the swallowed
 * fake-shift codes inside the Print Screen sequence, for
 * the inner bytes of the Pause sequence, and for non-key
 * bytes (command ACKs and friends, counted in
 * state.replies).  Modifier and lock state advance on the
 * event's own byte, so ev->mods is the snapshot a consumer
 * sees.  Held keys repeat as repeated press events, as the
 * hardware sends them. */
int tinycplat_input_decode_byte(uint8_t byte,
                                struct tinycplat_key_event *ev);

/* The US-layout character a key makes under a modifier
 * snapshot: letters honour Shift xor Caps (Ctrl+letter is
 * the control code), the digit row and punctuation honour
 * Shift, keypad digits arrive already resolved by the
 * decoder.  0 when the key makes no character. */
int tinycplat_input_ascii(uint16_t key, unsigned mods);

/* The live modifier snapshot. */
unsigned tinycplat_input_mods(void);

/* ------------------------------------------------------------------ */
/* Layer 2: convenience - open, delivery mode, the queues              */
/* ------------------------------------------------------------------ */

struct tinycplat_input_options {
    int backend;    /* TINYCPLAT_INPUT_BE_*; AUTO (0) resolves:
                       x86_64 -> 8042; aarch64 -> PL050 when its
                       identification answers at state.kbd_base,
                       else serial; riscv64 -> serial */
    int use_irq;    /* 0 = polling (default), 1 = interrupt delivery */
    int irq;        /* 0 = the backend's default; a nonzero value
                       (or a preset state.irq) wins */
    tinycplat_key_handler on_key; /* optional, may be 0 */
    void *on_key_ctx;
};

/* Open the input surface: resolve and initialise the
 * front-end, reset the decoder and the queues, record the
 * callback, and set the delivery mode (interrupt delivery
 * registers the surface's handler and arms the device and
 * its line; polling masks the line again when the
 * interrupt subsystem is up, so a polled surface is not
 * also drained by stray interrupts).  Opening an already
 * open surface re-applies the options - backend, delivery
 * mode, callback - and keeps the queued input; that is
 * how a caller moves from polling to interrupt delivery
 * mid-flow.  The interrupt subsystem itself (vectors,
 * controller, global enable) is tinycplat_irq_bringup's
 * business and is not redone here.
 * Returns 0, TINYCPLAT_INPUT_ENODEV (an explicitly
 * requested PS/2 backend is not on this machine) or
 * TINYCPLAT_INPUT_EINVAL (the backend does not exist on
 * this architecture). */
int  tinycplat_input_open(const struct tinycplat_input_options *opts);

/* Close: disarm interrupt delivery (device mask + line)
 * and mark the surface closed.  Queued input stays
 * readable. */
void tinycplat_input_close(void);

/* Drain the front-end into the queues now; returns how
 * many events it produced.  This is the polling path, and
 * it is the same drain the interrupt handler runs. */
int  tinycplat_input_poll(void);

/* Switch delivery on the open surface: arm (device mask,
 * handler registration, line) or disarm interrupt
 * delivery.  open() calls it; it is public so a flow can
 * start polled, arm interrupts through layer 2 and hand
 * back, per the interleave rule. */
int  tinycplat_input_irq_arm(int on);

/* Pop the oldest queued key event: 1 and *ev filled, or
 * 0 when the queue is empty. */
int  tinycplat_input_next_event(struct tinycplat_key_event *ev);

/* The decoded character stream: the next character, or -1
 * when empty.  Press events with a character feed it
 * (Enter arrives as '\r', Backspace as '\b'); the serial
 * backend's bytes feed it directly. */
int  tinycplat_input_getc(void);

/* Queued counts, for wait loops that must know whether
 * the interrupt path delivered without consuming. */
unsigned tinycplat_input_events_pending(void);
unsigned tinycplat_input_chars_pending(void);

#endif /* TINYCPLAT_INPUT_H */
