#include "hal.h"

#include <avr/boot.h>
#include <avr/interrupt.h>
#include <avr/io.h>
#include <util/atomic.h>

_Static_assert(F_CPU == 16000000UL, "Uno R3 profile requires 16 MHz");

static volatile uint32_t ticks_ms;

#define RX_CAPACITY 64u

static volatile uint8_t rx_bytes[RX_CAPACITY];
static volatile uint8_t rx_head;
static volatile uint8_t rx_tail;

ISR(USART_RX_vect)
{
    const uint8_t flags = UCSR0A;
    const uint8_t value = UDR0;
    const uint8_t next = (rx_head + 1u) & (RX_CAPACITY - 1u);
    if (next != rx_tail && !(flags & (_BV(FE0) | _BV(DOR0) | _BV(UPE0)))) {
        rx_bytes[rx_head] = value;
        rx_head = next;
    }
}

ISR(TIMER1_COMPA_vect)
{
    ++ticks_ms;
}

void line_hal_init(void)
{
    DDRB |= _BV(DDB5);
    line_hal_led(false);

    TCCR1A = 0;
    TCCR1B = 0;
    TCNT1 = 0;
    OCR1A = 249;
    TIFR1 = _BV(OCF1A);
    TIMSK1 = _BV(OCIE1A);
    TCCR1B = _BV(WGM12) | _BV(CS11) | _BV(CS10);

    UCSR0A = _BV(U2X0);
    UBRR0 = 16;
    UCSR0C = _BV(UCSZ01) | _BV(UCSZ00);
    UCSR0B = _BV(TXEN0) | _BV(RXEN0) | _BV(RXCIE0);
    sei();
}

uint32_t line_hal_millis(void)
{
    uint32_t value;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        value = ticks_ms;
    }
    return value;
}

uint32_t line_hal_mcu_signature(void)
{
    uint8_t vendor, family, device;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        vendor = boot_signature_byte_get(0x0000);
        family = boot_signature_byte_get(0x0002);
        device = boot_signature_byte_get(0x0004);
    }
    return ((uint32_t)vendor << 16) | ((uint32_t)family << 8) | device;
}

void line_hal_led(bool on)
{
    if (on) {
        PORTB |= _BV(PORTB5);
    } else {
        PORTB &= (uint8_t)~_BV(PORTB5);
    }
}

bool line_hal_adc_a0(uint16_t *sample)
{
    if (!(ADCSRA & _BV(ADEN))) {
        ADMUX = _BV(REFS0);
        ADCSRA = _BV(ADEN) | _BV(ADSC) | _BV(ADPS2) | _BV(ADPS1) | _BV(ADPS0);
        return false;
    }
    if (ADCSRA & _BV(ADSC)) return false;
    *sample = ADC;
    ADCSRA |= _BV(ADSC);
    return true;
}

bool line_hal_uart_try_write(uint8_t byte)
{
    if ((UCSR0A & _BV(UDRE0)) == 0) {
        return false;
    }
    UDR0 = byte;
    return true;
}

bool line_hal_uart_try_read(uint8_t *byte)
{
    const uint8_t tail = rx_tail;
    if (tail == rx_head) return false;
    *byte = rx_bytes[tail];
    rx_tail = (tail + 1u) & (RX_CAPACITY - 1u);
    return true;
}
