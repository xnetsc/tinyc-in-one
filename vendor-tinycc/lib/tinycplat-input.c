/* Input basics of the platform library (tinycplat-input.h):
 * the PS/2 keyboard behind an 8042 (x86_64) or a PL050 KMI
 * (aarch64), the console UART as an input line (riscv64, and
 * aarch64 on machines with no KMI), one scancode-set-1
 * decoder and the US character map above them.
 *
 * The device facts this file is written against were taken
 * from the devices as the acceptance machines implement
 * them (qemu 8.2.2 sources and device trees, each fact
 * re-verified by the round's probes):
 *
 *   - The PS/2 keyboard device powers up in scancode set 2
 *     with translation off and scanning on.  Behind the
 *     8042, translation is a controller mode-byte bit the
 *     controller pushes into the keyboard; enabling it is
 *     the classic PC arrangement and makes the host see
 *     set 1.  Behind the PL050 nothing translates, so the
 *     init commands the keyboard itself into set 1.
 *   - qemu's aarch64 virt machine has no KMI: the device
 *     tree carries no such node, and the PL050 type cannot
 *     be instantiated from the command line either (sysbus
 *     devices are user_creatable=false unless they opt in;
 *     the PL050 and its PrimeCell siblings do not).  The
 *     aarch64 AUTO backend therefore probes the PL050
 *     identification at state.kbd_base and falls back to
 *     the serial line when it does not answer - the same
 *     position riscv64 virt is in by construction.
 *   - The PL050 register model: word registers at byte
 *     offsets 0x00 CR / 0x04 STAT / 0x08 DATA / 0x0C CLKDIV
 *     / 0x10 IR; STAT bit 4 (RXFULL) says a byte waits in
 *     DATA; CR bit 4 (RXINTEN) gates the receive interrupt
 *     (CR bit 3 would force the emulated device's IRQ line
 *     high unconditionally, so this file only ever
 *     read-modify-writes bit 4); the PrimeCell ID words at
 *     0xFE0.. read 50 10 04 00 0D F0 05 B1.
 *   - The PL011's receive interrupt in the emulated device
 *     asserts at a one-byte trigger (the IFLS-based trigger
 *     is compiled out there); the arm below still programs
 *     the lowest receive level, which is what real PL011
 *     hardware needs for the same behaviour.
 *   - The vexpress wiring of the PL050 (the only boards the
 *     emulated device ships on): KMI0 at 0x1C060000, its
 *     interrupt GIC SPI 12 = id 44.
 */

#include "tinycplat-input.h"
#include "tinycplat-internal.h"

struct tinycplat_input_state tinycplat_input_state;

struct tinycplat_input_state *tinycplat_input_get_state(void)
{
    return &tinycplat_input_state;
}

/* ---------------------------------------------------------------- */
/* queues                                                              */

static void __input_ev_push(const struct tinycplat_key_event *ev)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    struct tinycplat_key_event *slot;
    if (st->ev_tail - st->ev_head >= TINYCPLAT_INPUT_EVQ) {
        st->ev_dropped++;
        return;
    }
    /* field-wise copy: a whole-struct assignment would pull
     * a memmove reference out of some backends, and the
     * freestanding runtime does not promise one */
    slot = &st->evq[st->ev_tail & (TINYCPLAT_INPUT_EVQ - 1)];
    slot->key = ev->key;
    slot->mods = ev->mods;
    slot->pressed = ev->pressed;
    slot->ch = ev->ch;
    st->ev_tail++;
}

static void __input_ch_push(uint8_t c)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    if (st->ch_tail - st->ch_head >= TINYCPLAT_INPUT_CHQ)
        return; /* characters drop silently; events carry the truth */
    st->chq[st->ch_tail & (TINYCPLAT_INPUT_CHQ - 1)] = c;
    st->ch_tail++;
}

int tinycplat_input_next_event(struct tinycplat_key_event *ev)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    const struct tinycplat_key_event *slot;
    if (st->ev_head == st->ev_tail)
        return 0;
    slot = &st->evq[st->ev_head & (TINYCPLAT_INPUT_EVQ - 1)];
    ev->key = slot->key;
    ev->mods = slot->mods;
    ev->pressed = slot->pressed;
    ev->ch = slot->ch;
    st->ev_head++;
    return 1;
}

int tinycplat_input_getc(void)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    uint8_t c;
    if (st->ch_head == st->ch_tail)
        return -1;
    c = st->chq[st->ch_head & (TINYCPLAT_INPUT_CHQ - 1)];
    st->ch_head++;
    return c;
}

unsigned tinycplat_input_events_pending(void)
{
    return tinycplat_input_state.ev_tail - tinycplat_input_state.ev_head;
}

unsigned tinycplat_input_chars_pending(void)
{
    return tinycplat_input_state.ch_tail - tinycplat_input_state.ch_head;
}

/* ---------------------------------------------------------------- */
/* the US character map                                                */

int tinycplat_input_ascii(uint16_t key, unsigned mods)
{
    int shift = (mods & TINYCPLAT_MOD_SHIFT) != 0;
    if (key >= 'a' && key <= 'z') {
        if (mods & TINYCPLAT_MOD_CTRL)
            return (int)(key - 'a') + 1;    /* Ctrl+letter */
        if (shift != ((mods & TINYCPLAT_MOD_CAPS) != 0))
            return (int)(key - 'a') + 'A';
        return key;
    }
    if (key >= '0' && key <= '9') {
        static const char shifted_digits[] = ")!@#$%^&*(";
        if (shift)
            return shifted_digits[key - '0'];
        return key;
    }
    switch (key) {
    case '-':  return shift ? '_' : '-';
    case '=':  return shift ? '+' : '=';
    case '[':  return shift ? '{' : '[';
    case ']':  return shift ? '}' : ']';
    case '\\': return shift ? '|' : '\\';
    case ';':  return shift ? ':' : ';';
    case '\'': return shift ? '"' : '\'';
    case ',':  return shift ? '<' : ',';
    case '.':  return shift ? '>' : '.';
    case '/':  return shift ? '?' : '/';
    case '`':  return shift ? '~' : '`';
    case ' ':  return ' ';
    case '\t': return '\t';
    case '\r': return '\r';
    case '\b': return '\b';
    case TINYCPLAT_KEY_ESC: return 0x1B;
    default:   return 0;
    }
}

/* ---------------------------------------------------------------- */
/* the set-1 decoder                                                   */

/* Keypad scancodes are marked in the tables as KP_BASE + n
 * (n = the digit, 10 for '.', and the navigation resolution
 * happens in the decoder, which knows the Num Lock state). */
#define KP_BASE 0x200
#define KP_NAV_BASE 0x220 /* KP_BASE+32+n: same key, Num Lock off */

static const uint16_t __set1_keys[128] = {
    /* 0x00 */ 0, TINYCPLAT_KEY_ESC, '1', '2', '3', '4', '5', '6',
    /* 0x08 */ '7', '8', '9', '0', '-', '=', '\b', '\t',
    /* 0x10 */ 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i',
    /* 0x18 */ 'o', 'p', '[', ']', '\r', TINYCPLAT_KEY_LCTRL, 'a', 's',
    /* 0x20 */ 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';',
    /* 0x28 */ '\'', '`', TINYCPLAT_KEY_LSHIFT, '\\', 'z', 'x', 'c', 'v',
    /* 0x30 */ 'b', 'n', 'm', ',', '.', '/', TINYCPLAT_KEY_RSHIFT, '*',
    /* 0x38 */ TINYCPLAT_KEY_LALT, ' ', TINYCPLAT_KEY_CAPSLOCK,
               TINYCPLAT_KEY_F1, TINYCPLAT_KEY_F2, TINYCPLAT_KEY_F3,
               TINYCPLAT_KEY_F4, TINYCPLAT_KEY_F5,
    /* 0x40 */ TINYCPLAT_KEY_F6, TINYCPLAT_KEY_F7, TINYCPLAT_KEY_F8,
               TINYCPLAT_KEY_F9, TINYCPLAT_KEY_F10,
               TINYCPLAT_KEY_NUMLOCK, TINYCPLAT_KEY_SCROLLLOCK,
    /* 0x47 */ KP_BASE + 7, KP_BASE + 8, KP_BASE + 9, '-',
               KP_BASE + 4, KP_BASE + 5, KP_BASE + 6, '+',
    /* 0x4F */ KP_BASE + 1, KP_BASE + 2, KP_BASE + 3,
               KP_BASE + 0, KP_BASE + 10,
               0, 0, 0,
    /* 0x57 */ TINYCPLAT_KEY_F11, TINYCPLAT_KEY_F12,
               0, 0, 0, 0, 0, 0,
    /* 0x5F..0x7F: unassigned in set 1 (33 entries) */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0
};

static const uint16_t __set1_e0_keys[128] = {
    /* 0x00..0x1B */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* 0x1C */ TINYCPLAT_KEY_KP_ENTER, TINYCPLAT_KEY_RCTRL,
    /* 0x1E..0x1F */ 0, 0,
    /* 0x20..0x34 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                     0, 0, 0, 0, 0,
    /* 0x35 */ TINYCPLAT_KEY_KP_SLASH, 0,
    /* 0x37 */ TINYCPLAT_KEY_PRINTSCREEN, TINYCPLAT_KEY_RALT,
    /* 0x39..0x46 */ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* 0x47 */ TINYCPLAT_KEY_HOME, TINYCPLAT_KEY_UP, TINYCPLAT_KEY_PGUP, 0,
               TINYCPLAT_KEY_LEFT, 0, TINYCPLAT_KEY_RIGHT, 0,
    /* 0x4F */ TINYCPLAT_KEY_END, TINYCPLAT_KEY_DOWN, TINYCPLAT_KEY_PGDN,
               TINYCPLAT_KEY_INSERT, TINYCPLAT_KEY_DELETE,
               0, 0, 0,
    /* 0x57..0x5A */ 0, 0, 0, 0,
    /* 0x5B */ TINYCPLAT_KEY_LWIN, TINYCPLAT_KEY_RWIN, TINYCPLAT_KEY_MENU,
    /* 0x5E..0x7F (34 entries) */
                     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                     0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                     0, 0
};

/* navigation identity of keypad digit n (Num Lock off) */
static uint16_t __kp_nav(unsigned n)
{
    switch (n) {
    case 0: return TINYCPLAT_KEY_INSERT;
    case 1: return TINYCPLAT_KEY_END;
    case 2: return TINYCPLAT_KEY_DOWN;
    case 3: return TINYCPLAT_KEY_PGDN;
    case 4: return TINYCPLAT_KEY_LEFT;
    case 5: return TINYCPLAT_KEY_NONE;
    case 6: return TINYCPLAT_KEY_RIGHT;
    case 7: return TINYCPLAT_KEY_HOME;
    case 8: return TINYCPLAT_KEY_UP;
    case 9: return TINYCPLAT_KEY_PGUP;
    case 10: return TINYCPLAT_KEY_DELETE;
    default: return TINYCPLAT_KEY_NONE;
    }
}

void tinycplat_input_decode_reset(void)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    st->mods = 0;
    st->dec_state = 0;
    st->dec_step = 0;
}

unsigned tinycplat_input_mods(void)
{
    return tinycplat_input_state.mods;
}

static void __input_apply_mod(struct tinycplat_input_state *st,
                              uint16_t key, int pressed)
{
    unsigned bit;
    switch (key) {
    case TINYCPLAT_KEY_LSHIFT: bit = TINYCPLAT_MOD_LSHIFT; break;
    case TINYCPLAT_KEY_RSHIFT: bit = TINYCPLAT_MOD_RSHIFT; break;
    case TINYCPLAT_KEY_LCTRL:  bit = TINYCPLAT_MOD_LCTRL;  break;
    case TINYCPLAT_KEY_RCTRL:  bit = TINYCPLAT_MOD_RCTRL;  break;
    case TINYCPLAT_KEY_LALT:   bit = TINYCPLAT_MOD_LALT;   break;
    case TINYCPLAT_KEY_RALT:   bit = TINYCPLAT_MOD_RALT;   break;
    case TINYCPLAT_KEY_CAPSLOCK:
        if (pressed)
            st->mods ^= TINYCPLAT_MOD_CAPS;
        return;
    case TINYCPLAT_KEY_NUMLOCK:
        if (pressed)
            st->mods ^= TINYCPLAT_MOD_NUM;
        return;
    default:
        return;
    }
    if (pressed)
        st->mods |= bit;
    else
        st->mods &= ~bit;
}

int tinycplat_input_decode_byte(uint8_t byte,
                                struct tinycplat_key_event *ev)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    uint16_t key;
    int pressed;

    /* The Pause key speaks a six-byte 0xE1 sequence and has
     * no break code; consume the sequence whole and report
     * one press at its third byte. */
    if (st->dec_state == 2) {
        static const uint8_t pause_seq[6] =
            { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 };
        if (byte != pause_seq[st->dec_step]) {
            st->dec_state = 0;
            st->dec_step = 0;
            st->replies++;
            return 0;
        }
        st->dec_step++;
        if (st->dec_step == 3) {
            ev->key = TINYCPLAT_KEY_PAUSE;
            ev->pressed = 1;
            ev->mods = (uint8_t)st->mods;
            ev->ch = 0;
            return 1;
        }
        if (st->dec_step >= 6) {
            st->dec_state = 0;
            st->dec_step = 0;
        }
        return 0;
    }
    if (byte == 0xE1 && st->dec_state == 0) {
        st->dec_state = 2;
        st->dec_step = 1;
        return 0;
    }
    if (byte == 0xE0) {
        st->dec_state = 1;
        return 0;
    }
    /* Non-key bytes from the device: command replies. */
    if (byte == 0xFA || byte == 0xFE || byte == 0x00 || byte == 0xFF) {
        st->dec_state = 0;
        st->replies++;
        return 0;
    }

    pressed = !(byte & 0x80);
    if (st->dec_state == 1) {
        unsigned code = byte & 0x7F;
        st->dec_state = 0;
        /* the fake shifts inside the Print Screen sequences
         * (E0 2A before a make, E0 AA after a break) carry no
         * event of their own */
        if (code == 0x2A)
            return 0;
        key = __set1_e0_keys[code];
    } else {
        key = __set1_keys[byte & 0x7F];
    }
    if (key >= KP_BASE && key < KP_BASE + 16) {
        unsigned n = key - KP_BASE;
        key = (st->mods & TINYCPLAT_MOD_NUM)
              ? (uint16_t)(n == 10 ? '.' : '0' + n)
              : __kp_nav(n);
    }
    if (!key) {
        st->replies++;
        return 0;
    }
    __input_apply_mod(st, key, pressed);
    ev->key = key;
    ev->pressed = (uint8_t)pressed;
    ev->mods = (uint8_t)st->mods;
    ev->ch = pressed ? tinycplat_input_ascii(key, st->mods) : 0;
    return 1;
}

/* ---------------------------------------------------------------- */
/* front-ends                                                          */

#if defined(TINYCPLAT_ARCH_X86_64)
/* ---------------- 8042 ---------------- */

uint8_t tinycplat_ps2_status(void)
{
    return tinycplat_inb(TINYCPLAT_PS2_STATUS);
}

uint8_t tinycplat_ps2_data_read(void)
{
    return tinycplat_inb(TINYCPLAT_PS2_DATA);
}

static void __ps2_wait_write(void)
{
    unsigned long n = 100000;
    while ((tinycplat_ps2_status() & TINYCPLAT_PS2_ST_IBF) && --n)
        ;
}

void tinycplat_ps2_data_write(uint8_t v)
{
    __ps2_wait_write();
    tinycplat_outb(TINYCPLAT_PS2_DATA, v);
}

void tinycplat_ps2_cmd_write(uint8_t v)
{
    __ps2_wait_write();
    tinycplat_outb(TINYCPLAT_PS2_CMD, v);
}

uint8_t tinycplat_ps2_mode_read(void)
{
    tinycplat_ps2_cmd_write(TINYCPLAT_PS2_CMD_READ_MODE);
    return tinycplat_ps2_data_read();
}

void tinycplat_ps2_mode_write(uint8_t v)
{
    tinycplat_ps2_cmd_write(TINYCPLAT_PS2_CMD_WRITE_MODE);
    tinycplat_ps2_data_write(v);
}

/* Drain one pending keyboard byte with a bounded wait for
 * it to arrive; -1 when nothing shows up. */
static int __ps2_wait_byte(void)
{
    unsigned long n = 200000;
    while (n--) {
        uint8_t st = tinycplat_ps2_status();
        if (st & TINYCPLAT_PS2_ST_OBF) {
            uint8_t b = tinycplat_ps2_data_read();
            if (st & TINYCPLAT_PS2_ST_AUX)
                continue;   /* a mouse byte: not ours, keep waiting */
            return b;
        }
    }
    return -1;
}

uint8_t tinycplat_ps2_init_raw(void)
{
    uint8_t mode;
    /* whatever is still in flight from firmware: drop it */
    while (tinycplat_ps2_status() & TINYCPLAT_PS2_ST_OBF)
        (void)tinycplat_ps2_data_read();
    tinycplat_ps2_cmd_write(TINYCPLAT_PS2_CMD_DISABLE_KBD);
    mode = tinycplat_ps2_mode_read();
    mode |= TINYCPLAT_PS2_MODE_KBD_INT | TINYCPLAT_PS2_MODE_XLATE;
    mode &= (uint8_t)~TINYCPLAT_PS2_MODE_DISABLE_KBD;
    tinycplat_ps2_mode_write(mode);
    tinycplat_ps2_cmd_write(TINYCPLAT_PS2_CMD_ENABLE_KBD);
    /* scanning on; the ACK is drained here so it never
     * reaches the decoder as a stray byte */
    tinycplat_ps2_data_write(TINYCPLAT_KBD_CMD_ENABLE);
    (void)__ps2_wait_byte();
    return mode;
}

static int __ps2_hw_read(void)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    uint8_t s = tinycplat_ps2_status();
    if (!(s & TINYCPLAT_PS2_ST_OBF))
        return -1;
    if (s & TINYCPLAT_PS2_ST_AUX) {
        (void)tinycplat_ps2_data_read();    /* mouse byte: not ours */
        st->replies++;
        return -1;
    }
    return tinycplat_ps2_data_read();
}

static void __ps2_hw_irq(int on)
{
    uint8_t mode = tinycplat_ps2_mode_read();
    if (on)
        mode |= TINYCPLAT_PS2_MODE_KBD_INT;
    else
        mode &= (uint8_t)~TINYCPLAT_PS2_MODE_KBD_INT;
    tinycplat_ps2_mode_write(mode);
}
#endif /* x86_64 */

#if defined(TINYCPLAT_ARCH_AARCH64)
/* ---------------- PL050 KMI ---------------- */

static unsigned long __kmi_base(void)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    if (!st->kbd_base)
        st->kbd_base = 0x1C060000ul;    /* vexpress KMI0 */
    return st->kbd_base;
}

uint32_t tinycplat_kmi_read(unsigned reg)
{
    return tinycplat_mmio_read32(__kmi_base() + reg);
}

void tinycplat_kmi_write(unsigned reg, uint32_t v)
{
    tinycplat_mmio_write32(__kmi_base() + reg, v);
}

int tinycplat_kmi_present(void)
{
    static const uint8_t id[8] =
        { 0x50, 0x10, 0x04, 0x00, 0x0D, 0xF0, 0x05, 0xB1 };
    unsigned i;
    for (i = 0; i < 8; i++)
        if (tinycplat_mmio_read32(__kmi_base() + 0xFE0 + 4 * i) != id[i])
            return 0;
    return 1;
}

/* Collect one command reply byte with a bounded wait. */
static int __kmi_wait_byte(void)
{
    unsigned long n = 200000;
    while (n--) {
        if (tinycplat_kmi_read(TINYCPLAT_KMI_STAT)
                & TINYCPLAT_KMI_ST_RXFULL)
            return (int)(tinycplat_kmi_read(TINYCPLAT_KMI_DATA) & 0xFF);
    }
    return -1;
}

int tinycplat_kmi_init_raw(void)
{
    if (!tinycplat_kmi_present())
        return TINYCPLAT_INPUT_ENODEV;
    /* receive interrupt off while the keyboard is set up */
    tinycplat_kmi_write(TINYCPLAT_KMI_CR,
                        tinycplat_kmi_read(TINYCPLAT_KMI_CR)
                        & ~TINYCPLAT_KMI_CR_RXINTEN);
    while (tinycplat_kmi_read(TINYCPLAT_KMI_STAT)
               & TINYCPLAT_KMI_ST_RXFULL)
        (void)tinycplat_kmi_read(TINYCPLAT_KMI_DATA);
    /* no translator on this path: the keyboard itself is
     * commanded into scancode set 1, then told to scan */
    tinycplat_kmi_write(TINYCPLAT_KMI_DATA, TINYCPLAT_KBD_CMD_SET_SCANSET);
    (void)__kmi_wait_byte();                    /* ACK */
    tinycplat_kmi_write(TINYCPLAT_KMI_DATA, 0x01);
    (void)__kmi_wait_byte();                    /* ACK */
    tinycplat_kmi_write(TINYCPLAT_KMI_DATA, TINYCPLAT_KBD_CMD_ENABLE);
    (void)__kmi_wait_byte();                    /* ACK */
    return 0;
}

static int __kmi_hw_read(void)
{
    if (!(tinycplat_kmi_read(TINYCPLAT_KMI_STAT)
              & TINYCPLAT_KMI_ST_RXFULL))
        return -1;
    return (int)(tinycplat_kmi_read(TINYCPLAT_KMI_DATA) & 0xFF);
}

static void __kmi_hw_irq(int on)
{
    uint32_t cr = tinycplat_kmi_read(TINYCPLAT_KMI_CR);
    if (on)
        cr |= TINYCPLAT_KMI_CR_RXINTEN;
    else
        cr &= ~TINYCPLAT_KMI_CR_RXINTEN;
    tinycplat_kmi_write(TINYCPLAT_KMI_CR, cr);
}
#endif /* aarch64 */

/* ---------------- the serial front-end ---------------- */

void tinycplat_input_serial_irq_hw(int on)
{
#if defined(TINYCPLAT_ARCH_AARCH64)
    /* PL011: interrupt mask at 0x38 (receive + receive
     * timeout), trigger levels at 0x34 (receive field to
     * its lowest), stale status cleared through 0x44. */
    unsigned imsc = tinycplat_serial_reg_read(0x38);
    unsigned ifls = tinycplat_serial_reg_read(0x34);
    ifls &= ~(0x7u << 3);
    tinycplat_serial_reg_write(0x34, ifls);
    if (on)
        imsc |= (1u << 4) | (1u << 6);
    else
        imsc &= ~((1u << 4) | (1u << 6));
    tinycplat_serial_reg_write(0x38, imsc);
    tinycplat_serial_reg_write(0x44, (1u << 4) | (1u << 6));
#else
    /* 16550: IER bit 0 is the received-data interrupt. */
    unsigned ier = tinycplat_serial_reg_read(1);
    if (on)
        ier |= 0x01;
    else
        ier &= ~0x01u;
    tinycplat_serial_reg_write(1, ier);
#endif
}

static int __serial_hw_read(void)
{
    return tinycplat_serial_getc();
}

static void __serial_hw_irq(int on)
{
    tinycplat_input_serial_irq_hw(on);
}

/* ---------------- dispatch on the live backend ---------------- */

int tinycplat_input_hw_read(void)
{
    switch (tinycplat_input_state.backend) {
#if defined(TINYCPLAT_ARCH_X86_64)
    case TINYCPLAT_INPUT_BE_8042:
        return __ps2_hw_read();
#endif
#if defined(TINYCPLAT_ARCH_AARCH64)
    case TINYCPLAT_INPUT_BE_PL050:
        return __kmi_hw_read();
#endif
    case TINYCPLAT_INPUT_BE_SERIAL:
        return __serial_hw_read();
    default:
        return -1;
    }
}

void tinycplat_input_hw_write(uint8_t byte)
{
    switch (tinycplat_input_state.backend) {
#if defined(TINYCPLAT_ARCH_X86_64)
    case TINYCPLAT_INPUT_BE_8042:
        tinycplat_ps2_data_write(byte);
        break;
#endif
#if defined(TINYCPLAT_ARCH_AARCH64)
    case TINYCPLAT_INPUT_BE_PL050:
        tinycplat_kmi_write(TINYCPLAT_KMI_DATA, byte);
        break;
#endif
    default:
        break;  /* the serial line has no keyboard device */
    }
}

void tinycplat_input_hw_irq(int on)
{
    switch (tinycplat_input_state.backend) {
#if defined(TINYCPLAT_ARCH_X86_64)
    case TINYCPLAT_INPUT_BE_8042:
        __ps2_hw_irq(on);
        break;
#endif
#if defined(TINYCPLAT_ARCH_AARCH64)
    case TINYCPLAT_INPUT_BE_PL050:
        __kmi_hw_irq(on);
        break;
#endif
    case TINYCPLAT_INPUT_BE_SERIAL:
        __serial_hw_irq(on);
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------- */
/* the drain: hardware bytes -> events + characters                    */

static void __input_deliver(const struct tinycplat_key_event *ev)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    __input_ev_push(ev);
    st->events_in++;
    if (st->on_key)
        st->on_key(ev, st->on_key_ctx);
    if (ev->pressed && ev->ch)
        __input_ch_push((uint8_t)ev->ch);
}

/* A serial byte becomes a make-only event whose key is the
 * byte's console identity. */
static void __input_serial_byte(uint8_t b)
{
    struct tinycplat_key_event ev;
    ev.mods = 0;
    ev.pressed = 1;
    switch (b) {
    case '\r': case '\n':
        ev.key = '\r'; ev.ch = '\r';
        break;
    case 0x7F: case 0x08:
        ev.key = '\b'; ev.ch = '\b';
        break;
    default:
        ev.key = b; ev.ch = b;
        break;
    }
    __input_deliver(&ev);
}

static int __input_drain(void)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    int produced = 0, i;
    for (i = 0; i < 512; i++) {
        int b = tinycplat_input_hw_read();
        struct tinycplat_key_event ev;
        if (b < 0)
            break;
        st->bytes_in++;
        if (st->backend == TINYCPLAT_INPUT_BE_SERIAL) {
            __input_serial_byte((uint8_t)b);
            produced++;
        } else if (tinycplat_input_decode_byte((uint8_t)b, &ev)) {
            __input_deliver(&ev);
            produced++;
        }
    }
    return produced;
}

int tinycplat_input_poll(void)
{
    if (!(tinycplat_input_state.flags & TINYCPLAT_INPUT_F_OPEN))
        return 0;
    return __input_drain();
}

static int __tinycplat_input_irq(int irq, struct tinycplat_regs *frame,
                                 void *ctx)
{
    (void)irq; (void)frame; (void)ctx;
    (void)__input_drain();
    return 0;
}

/* ---------------------------------------------------------------- */
/* layer 2                                                             */

static int __input_default_irq(int backend)
{
    switch (backend) {
    case TINYCPLAT_INPUT_BE_8042:
        return 1;                       /* ISA IRQ1 */
    case TINYCPLAT_INPUT_BE_PL050:
        return 44;                      /* vexpress KMI0: SPI 12 */
    case TINYCPLAT_INPUT_BE_SERIAL:
#if defined(TINYCPLAT_ARCH_X86_64)
        return 4;                       /* COM1 */
#elif defined(TINYCPLAT_ARCH_AARCH64)
        return 33;                      /* virt PL011: SPI 1 */
#else
        return 10;                      /* virt PLIC UART0_IRQ */
#endif
    default:
        return -1;
    }
}

static int __input_resolve_backend(int want)
{
#if defined(TINYCPLAT_ARCH_X86_64)
    if (want == TINYCPLAT_INPUT_BE_AUTO)
        return TINYCPLAT_INPUT_BE_8042;
    if (want == TINYCPLAT_INPUT_BE_8042 ||
        want == TINYCPLAT_INPUT_BE_SERIAL)
        return want;
    return TINYCPLAT_INPUT_EINVAL;
#elif defined(TINYCPLAT_ARCH_AARCH64)
    if (want == TINYCPLAT_INPUT_BE_AUTO)
        return tinycplat_kmi_present() ? TINYCPLAT_INPUT_BE_PL050
                                       : TINYCPLAT_INPUT_BE_SERIAL;
    if (want == TINYCPLAT_INPUT_BE_PL050 ||
        want == TINYCPLAT_INPUT_BE_SERIAL)
        return want;
    return TINYCPLAT_INPUT_EINVAL;
#else /* riscv64 */
    if (want == TINYCPLAT_INPUT_BE_AUTO ||
        want == TINYCPLAT_INPUT_BE_SERIAL)
        return TINYCPLAT_INPUT_BE_SERIAL;
    return TINYCPLAT_INPUT_EINVAL;
#endif
}

int tinycplat_input_irq_arm(int on)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    if (!(st->flags & TINYCPLAT_INPUT_F_OPEN))
        return TINYCPLAT_INPUT_EINVAL;
    if (on) {
        if (!st->irq)
            st->irq = __input_default_irq(st->backend);
        tinycplat_irq_register(st->irq, __tinycplat_input_irq, 0);
        tinycplat_input_hw_irq(1);
        if (tinycplat_state.flags & TINYCPLAT_F_CONTROLLER)
            tinycplat_irq_line_enable(st->irq, 1);
        st->flags |= TINYCPLAT_INPUT_F_IRQ;
    } else {
        tinycplat_input_hw_irq(0);
        if ((tinycplat_state.flags & TINYCPLAT_F_CONTROLLER) && st->irq > 0)
            tinycplat_irq_line_enable(st->irq, 0);
        st->flags &= ~TINYCPLAT_INPUT_F_IRQ;
    }
    return 0;
}

int tinycplat_input_open(const struct tinycplat_input_options *opts)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    int want = TINYCPLAT_INPUT_BE_AUTO, use_irq = 0, irq = 0;
    int backend, reopen;

    if (opts) {
        want = opts->backend;
        use_irq = opts->use_irq;
        irq = opts->irq;
    }
    backend = __input_resolve_backend(want);
    if (backend == TINYCPLAT_INPUT_EINVAL)
        return TINYCPLAT_INPUT_EINVAL;

    reopen = (st->flags & TINYCPLAT_INPUT_F_OPEN) && st->backend == backend;
    if (!reopen) {
        /* front-end init for the (new) backend */
        switch (backend) {
#if defined(TINYCPLAT_ARCH_X86_64)
        case TINYCPLAT_INPUT_BE_8042:
            (void)tinycplat_ps2_init_raw();
            break;
#endif
#if defined(TINYCPLAT_ARCH_AARCH64)
        case TINYCPLAT_INPUT_BE_PL050:
            if (tinycplat_kmi_init_raw() != 0)
                return TINYCPLAT_INPUT_ENODEV;
            break;
#endif
        case TINYCPLAT_INPUT_BE_SERIAL:
            if (!(tinycplat_state.flags & TINYCPLAT_F_SERIAL))
                tinycplat_serial_init_raw(115200);
            break;
        default:
            return TINYCPLAT_INPUT_EINVAL;
        }
        st->backend = backend;
        tinycplat_input_decode_reset();
        st->ev_head = st->ev_tail = 0;
        st->ch_head = st->ch_tail = 0;
        st->flags &= ~TINYCPLAT_INPUT_F_IRQ;
    }
    if (opts) {
        st->on_key = opts->on_key;
        st->on_key_ctx = opts->on_key_ctx;
        if (irq)
            st->irq = irq;      /* an explicit number wins */
    }
    st->flags |= TINYCPLAT_INPUT_F_OPEN;
    return tinycplat_input_irq_arm(use_irq);
}

void tinycplat_input_close(void)
{
    struct tinycplat_input_state *st = &tinycplat_input_state;
    if (st->flags & TINYCPLAT_INPUT_F_IRQ)
        (void)tinycplat_input_irq_arm(0);
    st->flags &= ~TINYCPLAT_INPUT_F_OPEN;
}
