/*
 * PIA Tester firmware - ThatOldPinball.com   (rev c)
 * Target: ATmega328P-AU @ 20 MHz external crystal, PIA Tester V3 board
 *
 * Tests a 6821 / 68A21 / 68B21 (and pin-compatible 6520) PIA in the ZIF socket
 * and loops forever as an overnight soak test.
 *
 * Board connections (from PIA_Tester_V3 netlist):
 *   PORTD[7:0]  = PIA D7..D0 (pins 26..33)
 *   PB0 = E (25)        PB1 = R/W (21)      PB2 = RS0 (36)
 *   PB3 = RS1 (35)      PB4 = /CS2 (23)     PB5 = /RESET (34)
 *   PC0 = CS0 (22)      PC1 = CS1 (24)
 *   PC2 = /IRQA (38, 3.3k pull-up)          PC3 = /IRQB (37, 3.3k pull-up)
 *   PC4 = green LED     PC5 = red LED       ADC6 = speed-select jumper J3
 *   On board: PAn <-> PBn through 1k (RN1/RN2), CA2 -> CB1 (R5), CB2 -> CA1 (R6)
 *
 * NOTE: PB3/PB4/PB5 are also the ISP lines (MOSI/MISO/SCK).
 *       Take the PIA out of the socket before programming.
 *
 * Speed jumper J3:  no jumper (divider, ~2.5V) = 6821  (1.0 MHz timing)
 *                   pins 1-2 (GND)             = 68A21 (1.5 MHz timing)
 *                   pins 2-3 (+5V)             = 68B21 (2.0 MHz timing)
 *
 * LEDs:
 *   power-up: red+green on 0.5 s, then green blinks 1/2/3 times = 6821/68A21/68B21
 *   running:  green toggles once per full pass; red off
 *   failure:  testing stops, green off, red blinks the failure code
 *             (N blinks, pause, repeat). Codes listed in fail_code_t below.
 *
 * Revision history:
 *   rev a  initial release
 *   rev b  E kept running during control-line tests; failure codes 12-15
 *   rev c  idle E pulses sent with the PIA DESELECTED, E free-running between
 *          passes. The 6821 only latches CA1/CB1 edges into its interrupt
 *          flags across E cycles where it is not selected.
 *
 * MIT License - see LICENSE. No warranty. Use at your own risk.
 */

#define F_CPU 20000000UL
#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>

/* ---------- pins ---------- */
#define E_BIT    0
#define RW_BIT   1
#define RS0_BIT  2
#define RS1_BIT  3
#define CS2N_BIT 4
#define RSTN_BIT 5
#define CS0_BIT  0
#define CS1_BIT  1
#define IRQA_BIT 2
#define IRQB_BIT 3
#define LEDG_BIT 4
#define LEDR_BIT 5

/* register select values (RS1:RS0) */
#define REG_A    0   /* DDRA or PDRA, depending on CRA bit 2 */
#define REG_CRA  1
#define REG_B    2   /* DDRB or PDRB, depending on CRB bit 2 */
#define REG_CRB  3

/* control register bits */
#define CR_IRQ1_EN  0x01
#define CR_IRQ1_POS 0x02   /* 1 = rising edge on CA1/CB1 */
#define CR_PDR      0x04   /* 1 = data register, 0 = DDR */
#define CR_C2_OUT_L 0x30   /* CA2/CB2 manual output, low  */
#define CR_C2_OUT_H 0x38   /* CA2/CB2 manual output, high */
#define CR_IRQ2     0x40   /* read-only flag */
#define CR_IRQ1     0x80   /* read-only flag */

typedef enum {
    F_NONE = 0,
    F_RESET_STATE   = 1,  /* registers not 0 after /RESET */
    F_DDRA_RW       = 2,  /* DDRA write/read-back (data bus / register fault) */
    F_DDRB_RW       = 3,
    F_CRA_RW        = 4,
    F_CRB_RW        = 5,
    F_PA_TO_PB      = 6,  /* port A outputs -> port B inputs */
    F_PB_TO_PA      = 7,  /* port B outputs -> port A inputs */
    F_CA2_CB1       = 8,  /* CA2 output / CB1 edge flag / IRQB */
    F_CB2_CA1       = 9,  /* CB2 output / CA1 edge flag / IRQA */
    F_IRQ_MASK      = 10, /* IRQ pin asserted while interrupt disabled */
    F_CHIP_SELECT   = 11, /* chip responded while deselected */
    F_CB1_IRQPIN    = 12, /* CB1 flag set, but /IRQB pin did not go low */
    F_CB1_STUCK     = 13, /* CB1 flag set before the edge, or would not clear */
    F_CA1_IRQPIN    = 14, /* CA1 flag set, but /IRQA pin did not go low */
    F_CA1_STUCK     = 15, /* CA1 flag set before the edge, or would not clear */
} fail_code_t;

/* ---------- speed grades ---------- */
/* E-high is held for at least the datasheet minimum PW(EH) for the grade:
 * 6821 450 ns, 68A21 280 ns, 68B21 220 ns. One cycle = 50 ns at 20 MHz.
 * The read samples the bus at the end of E-high, so read data must be valid
 * within about that time (datasheet tDDR max: 320 / 220 / 180 ns). Delays
 * include one extra cycle to allow for the AVR's input synchronizer.
 * This is a functional at-speed check, not a full parametric timing test. */
static uint8_t grade;   /* 0 = 6821, 1 = 68A21, 2 = 68B21 */

static inline void addr_setup(uint8_t reg, uint8_t rw)
{
    uint8_t b = PORTB & ~((1<<RW_BIT)|(1<<RS0_BIT)|(1<<RS1_BIT)|(1<<E_BIT));
    if (rw)       b |= (1<<RW_BIT);
    if (reg & 1)  b |= (1<<RS0_BIT);
    if (reg & 2)  b |= (1<<RS1_BIT);
    PORTB = b;
}

#define EHIGH_DELAY(g) do { \
    if ((g) == 0)      __builtin_avr_delay_cycles(9); \
    else if ((g) == 1) __builtin_avr_delay_cycles(6); \
    else               __builtin_avr_delay_cycles(5); \
} while (0)

static inline __attribute__((always_inline))
void bus_write(uint8_t reg, uint8_t val, const uint8_t g)
{
    addr_setup(reg, 0);
    DDRD = 0xFF;
    PORTD = val;
    _delay_us(0.2);                 /* address/data setup while E low */
    PORTB |= (1<<E_BIT);
    EHIGH_DELAY(g);
    PORTB &= ~(1<<E_BIT);           /* PIA latches on E falling */
    _delay_us(0.5);                 /* E low time + data hold */
    DDRD = 0x00;
    PORTD = 0xFF;                   /* pull-ups: an undriven bus reads 0xFF */
}

static inline __attribute__((always_inline))
uint8_t bus_read(uint8_t reg, const uint8_t g)
{
    uint8_t v;
    DDRD = 0x00;
    PORTD = 0xFF;
    addr_setup(reg, 1);
    _delay_us(0.2);
    PORTB |= (1<<E_BIT);
    EHIGH_DELAY(g);
    v = PIND;                       /* sample at end of E high */
    PORTB &= ~(1<<E_BIT);
    _delay_us(0.5);
    return v;
}

/* one timing-exact copy per grade; the grade is chosen once at power-up */
static void    w0(uint8_t r, uint8_t v) { bus_write(r, v, 0); }
static void    w1(uint8_t r, uint8_t v) { bus_write(r, v, 1); }
static void    w2(uint8_t r, uint8_t v) { bus_write(r, v, 2); }
static uint8_t r0(uint8_t r) { return bus_read(r, 0); }
static uint8_t r1(uint8_t r) { return bus_read(r, 1); }
static uint8_t r2(uint8_t r) { return bus_read(r, 2); }

static void    (*pia_write)(uint8_t, uint8_t) = w0;
static uint8_t (*pia_read)(uint8_t)           = r0;

static void select_chip(uint8_t on)
{
    if (on) { PORTC |= (1<<CS0_BIT)|(1<<CS1_BIT); PORTB &= ~(1<<CS2N_BIT); }
    else    { PORTC &= ~((1<<CS0_BIT)|(1<<CS1_BIT)); PORTB |= (1<<CS2N_BIT); }
}

static void pia_reset(void)
{
    PORTB &= ~(1<<RSTN_BIT);
    _delay_us(10);                  /* datasheet min 1 us */
    PORTB |= (1<<RSTN_BIT);
    _delay_us(10);
}

/* Keep E running like a real board: E pulses with the PIA DESELECTED.
 * The 6821 is not fully static; its control-line edge detection and
 * interrupt flags update on E cycles during which it is not selected
 * (datasheet Fig. 13: "assumes part was deselected during any previous
 * E pulse"). About 1 us per pulse, roughly a 1 MHz bus.                */
static void pia_idle(uint16_t n)
{
    PORTB |= (1<<CS2N_BIT);                /* deselect */
    while (n--) {
        PORTB |= (1<<E_BIT);
        __builtin_avr_delay_cycles(10);    /* ~500 ns high */
        PORTB &= ~(1<<E_BIT);
        __builtin_avr_delay_cycles(8);     /* ~500 ns low  */
    }
    PORTB &= ~(1<<CS2N_BIT);               /* reselect */
}

static inline uint8_t irqa_low(void) { return !(PINC & (1<<IRQA_BIT)); }
static inline uint8_t irqb_low(void) { return !(PINC & (1<<IRQB_BIT)); }

static void led(uint8_t g, uint8_t r)
{
    if (g) PORTC |= (1<<LEDG_BIT); else PORTC &= ~(1<<LEDG_BIT);
    if (r) PORTC |= (1<<LEDR_BIT); else PORTC &= ~(1<<LEDR_BIT);
}

static void delay_ms(uint16_t ms) { while (ms--) _delay_ms(1); }

static const uint8_t patterns[] = {
    0x00, 0xFF, 0x55, 0xAA, 0x01, 0x02, 0x04, 0x08,
    0x10, 0x20, 0x40, 0x80, 0xFE, 0xFD, 0xFB, 0xF7,
    0xEF, 0xDF, 0xBF, 0x7F, 0x33, 0xCC, 0x0F, 0xF0
};
#define NPAT (sizeof(patterns))

/* ---------- tests ---------- */

static uint8_t test_reset_state(void)
{
    pia_reset();
    if (pia_read(REG_CRA) != 0x00) return F_RESET_STATE;
    if (pia_read(REG_CRB) != 0x00) return F_RESET_STATE;
    if (pia_read(REG_A)   != 0x00) return F_RESET_STATE;  /* DDRA */
    if (pia_read(REG_B)   != 0x00) return F_RESET_STATE;  /* DDRB */
    return F_NONE;
}

static uint8_t test_registers(void)
{
    uint8_t i, p;
    pia_reset();
    for (i = 0; i < NPAT; i++) {
        p = patterns[i];
        pia_write(REG_A, p);   if (pia_read(REG_A) != p) return F_DDRA_RW;
        pia_write(REG_B, p);   if (pia_read(REG_B) != p) return F_DDRB_RW;
    }
    /* control registers: bits 0-5 writable, 6-7 are read-only flags */
    for (i = 0; i < NPAT; i++) {
        p = patterns[i] & 0x3F;
        pia_write(REG_CRA, p); if ((pia_read(REG_CRA) & 0x3F) != p) return F_CRA_RW;
        pia_write(REG_CRB, p); if ((pia_read(REG_CRB) & 0x3F) != p) return F_CRB_RW;
    }
    pia_reset();
    return F_NONE;
}

static uint8_t test_ports(void)
{
    uint8_t i, p;
    pia_reset();
    /* A out, B in */
    pia_write(REG_A, 0xFF);                 /* DDRA all outputs */
    pia_write(REG_B, 0x00);                 /* DDRB all inputs  */
    pia_write(REG_CRA, CR_PDR);
    pia_write(REG_CRB, CR_PDR);
    for (i = 0; i < NPAT; i++) {
        p = patterns[i];
        pia_write(REG_A, p);
        _delay_us(5);
        if (pia_read(REG_B) != p) return F_PA_TO_PB;
    }
    /* B out, A in */
    pia_write(REG_CRA, 0); pia_write(REG_CRB, 0);
    pia_write(REG_A, 0x00);
    pia_write(REG_B, 0xFF);
    pia_write(REG_CRA, CR_PDR);
    pia_write(REG_CRB, CR_PDR);
    for (i = 0; i < NPAT; i++) {
        p = patterns[i];
        pia_write(REG_B, p);
        _delay_us(5);
        if (pia_read(REG_A) != p) return F_PB_TO_PA;
    }
    pia_reset();
    return F_NONE;
}

/* drive CA2 (manual output) into CB1, check CRB flag and /IRQB */
static uint8_t test_ca2_cb1(void)
{
    uint8_t edge;
    for (edge = 0; edge < 2; edge++) {     /* 0 = falling, 1 = rising */
        pia_reset();
        /* start level: opposite of the edge we want */
        pia_write(REG_CRA, CR_PDR | (edge ? CR_C2_OUT_L : CR_C2_OUT_H));
        pia_idle(32);
        pia_write(REG_CRB, CR_PDR | CR_IRQ1_EN | (edge ? CR_IRQ1_POS : 0));
        pia_idle(32);
        (void)pia_read(REG_B);             /* clear any stale flag */
        pia_idle(32);
        if (pia_read(REG_CRB) & CR_IRQ1)   return F_CB1_STUCK;
        if (irqb_low())                    return F_CB1_STUCK;
        /* make the edge */
        pia_write(REG_CRA, CR_PDR | (edge ? CR_C2_OUT_H : CR_C2_OUT_L));
        pia_idle(32);
        if (!(pia_read(REG_CRB) & CR_IRQ1)) return F_CA2_CB1;
        if (!irqb_low())                     return F_CB1_IRQPIN;
        (void)pia_read(REG_B);             /* reading PDRB clears the flag */
        pia_idle(32);
        if (pia_read(REG_CRB) & CR_IRQ1)   return F_CB1_STUCK;
        if (irqb_low())                    return F_CB1_STUCK;
    }
    /* flag set but interrupt disabled: /IRQB must stay high */
    pia_reset();
    pia_write(REG_CRA, CR_PDR | CR_C2_OUT_L);
    pia_idle(32);
    pia_write(REG_CRB, CR_PDR | CR_IRQ1_POS);
    pia_idle(32);
    (void)pia_read(REG_B);
    pia_write(REG_CRA, CR_PDR | CR_C2_OUT_H);
    pia_idle(32);
    if (!(pia_read(REG_CRB) & CR_IRQ1)) return F_CA2_CB1;
    if (irqb_low())                      return F_IRQ_MASK;
    pia_reset();
    return F_NONE;
}

/* drive CB2 (manual output) into CA1, check CRA flag and /IRQA */
static uint8_t test_cb2_ca1(void)
{
    uint8_t edge;
    for (edge = 0; edge < 2; edge++) {
        pia_reset();
        pia_write(REG_CRB, CR_PDR | (edge ? CR_C2_OUT_L : CR_C2_OUT_H));
        pia_idle(32);
        pia_write(REG_CRA, CR_PDR | CR_IRQ1_EN | (edge ? CR_IRQ1_POS : 0));
        pia_idle(32);
        (void)pia_read(REG_A);
        pia_idle(32);
        if (pia_read(REG_CRA) & CR_IRQ1)   return F_CA1_STUCK;
        if (irqa_low())                    return F_CA1_STUCK;
        pia_write(REG_CRB, CR_PDR | (edge ? CR_C2_OUT_H : CR_C2_OUT_L));
        pia_idle(32);
        if (!(pia_read(REG_CRA) & CR_IRQ1)) return F_CB2_CA1;
        if (!irqa_low())                     return F_CA1_IRQPIN;
        (void)pia_read(REG_A);
        pia_idle(32);
        if (pia_read(REG_CRA) & CR_IRQ1)   return F_CA1_STUCK;
        if (irqa_low())                    return F_CA1_STUCK;
    }
    pia_reset();
    pia_write(REG_CRB, CR_PDR | CR_C2_OUT_L);
    pia_idle(32);
    pia_write(REG_CRA, CR_PDR | CR_IRQ1_POS);
    pia_idle(32);
    (void)pia_read(REG_A);
    pia_write(REG_CRB, CR_PDR | CR_C2_OUT_H);
    pia_idle(32);
    if (!(pia_read(REG_CRA) & CR_IRQ1)) return F_CB2_CA1;
    if (irqa_low())                      return F_IRQ_MASK;
    pia_reset();
    return F_NONE;
}

/* writes with one select line inactive must be ignored */
static uint8_t test_chip_select(void)
{
    uint8_t k;
    for (k = 0; k < 3; k++) {
        pia_reset();
        pia_write(REG_A, 0x5A);                     /* DDRA = 0x5A while selected */
        if (k == 0) PORTC &= ~(1<<CS0_BIT);
        if (k == 1) PORTC &= ~(1<<CS1_BIT);
        if (k == 2) PORTB |=  (1<<CS2N_BIT);
        pia_write(REG_A, 0xA5);                     /* should be ignored */
        if (pia_read(REG_A) != 0xFF) {              /* bus must float (pull-ups) */
            select_chip(1); return F_CHIP_SELECT;
        }
        select_chip(1);
        if (pia_read(REG_A) != 0x5A) return F_CHIP_SELECT;
    }
    pia_reset();
    return F_NONE;
}

/* ---------- main ---------- */

static uint8_t read_grade(void)
{
    uint16_t v;
    ADMUX  = (1<<REFS0) | 6;                 /* AVcc ref, ADC6 */
    ADCSRA = (1<<ADEN) | 7;                  /* /128 */
    ADCSRA |= (1<<ADSC); while (ADCSRA & (1<<ADSC));
    ADCSRA |= (1<<ADSC); while (ADCSRA & (1<<ADSC));
    v = ADC;
    ADCSRA = 0;
    if (v < 256) return 1;                   /* jumper to GND: 68A21 */
    if (v > 768) return 2;                   /* jumper to +5V: 68B21 */
    return 0;                                /* open: 6821 */
}

static void blink_forever(uint8_t code)
{
    uint8_t i;
    select_chip(0);
    for (;;) {
        for (i = 0; i < code; i++) {
            led(0, 1); delay_ms(250);
            led(0, 0); delay_ms(250);
        }
        delay_ms(1500);
    }
}

int main(void)
{
    uint8_t i, f, g = 0;

    /* control lines: E low, R/W high (read), deselected, /RESET low */
    PORTB = (1<<RW_BIT) | (1<<CS2N_BIT);
    DDRB  = (1<<E_BIT)|(1<<RW_BIT)|(1<<RS0_BIT)|(1<<RS1_BIT)|(1<<CS2N_BIT)|(1<<RSTN_BIT);
    PORTC = 0;
    DDRC  = (1<<CS0_BIT)|(1<<CS1_BIT)|(1<<LEDG_BIT)|(1<<LEDR_BIT);
    DDRD  = 0x00; PORTD = 0xFF;

    led(1, 1); delay_ms(500); led(0, 0); delay_ms(300);

    grade = read_grade();
    if (grade == 1) { pia_write = w1; pia_read = r1; }
    if (grade == 2) { pia_write = w2; pia_read = r2; }
    for (i = 0; i <= grade; i++) { led(1, 0); delay_ms(200); led(0, 0); delay_ms(300); }
    delay_ms(500);

    PORTB |= (1<<RSTN_BIT);
    select_chip(1);

    for (;;) {
        if ((f = test_reset_state()))  blink_forever(f);
        if ((f = test_registers()))    blink_forever(f);
        if ((f = test_ports()))        blink_forever(f);
        if ((f = test_ca2_cb1()))      blink_forever(f);
        if ((f = test_cb2_ca1()))      blink_forever(f);
        if ((f = test_chip_select()))  blink_forever(f);
        g ^= 1;
        led(g, 0);
        pia_idle(60000);   /* ~60 ms of free-running E between passes */
    }
}
