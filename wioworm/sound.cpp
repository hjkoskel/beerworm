// The buzzer pin is driven with 187.5 kHz PWM from TCC0, far above what the
// buzzer can follow, so it responds to the duty cycle like to a voltage. TC4
// interrupts at the sample rate and sets the duty cycle from the next sample.
// Both timers run from generic clock 1, which the core sets to 48 MHz.
#include <Arduino.h>
#include "wiring_private.h"

#include "sound.h"

#define CLOCK_HZ 48000000
#define PWM_CHANNEL 4 // the buzzer pin PD11 is TCC0 WO[4]

static const uint8_t *volatile play_position;
static volatile uint32_t play_left;

static void connect_clock(uint8_t peripheral)
{
    GCLK->PCHCTRL[peripheral].reg = GCLK_PCHCTRL_GEN_GCLK1 | GCLK_PCHCTRL_CHEN;
    while (!(GCLK->PCHCTRL[peripheral].reg & GCLK_PCHCTRL_CHEN)) {
    }
}

void sound_init(void)
{
    pinPeripheral(WIO_BUZZER, PIO_TCC_PDEC);

    connect_clock(TCC0_GCLK_ID);
    TCC0->CTRLA.bit.SWRST = 1;
    while (TCC0->SYNCBUSY.bit.SWRST) {
    }
    TCC0->CTRLA.reg = TCC_CTRLA_PRESCALER_DIV1;
    TCC0->WAVE.reg = TCC_WAVE_WAVEGEN_NPWM;
    while (TCC0->SYNCBUSY.bit.WAVE) {
    }
    TCC0->PER.reg = 0xFF;
    while (TCC0->SYNCBUSY.bit.PER) {
    }
    TCC0->CC[PWM_CHANNEL].reg = 0; // silent, and no current through the buzzer
    while (TCC0->SYNCBUSY.bit.CC4) {
    }
    TCC0->CTRLA.bit.ENABLE = 1;
    while (TCC0->SYNCBUSY.bit.ENABLE) {
    }

    connect_clock(TC4_GCLK_ID);
    TC4->COUNT16.CTRLA.bit.SWRST = 1;
    while (TC4->COUNT16.SYNCBUSY.bit.SWRST) {
    }
    TC4->COUNT16.CTRLA.reg = TC_CTRLA_MODE_COUNT16 | TC_CTRLA_PRESCALER_DIV1;
    TC4->COUNT16.WAVE.reg = TC_WAVE_WAVEGEN_MFRQ;
    TC4->COUNT16.CC[0].reg = CLOCK_HZ / SAMPLE_RATE - 1;
    while (TC4->COUNT16.SYNCBUSY.bit.CC0) {
    }
    TC4->COUNT16.INTENSET.reg = TC_INTENSET_MC0;
    NVIC_SetPriority(TC4_IRQn, 1);
    NVIC_EnableIRQ(TC4_IRQn);
    TC4->COUNT16.CTRLA.bit.ENABLE = 1;
    while (TC4->COUNT16.SYNCBUSY.bit.ENABLE) {
    }
}

void sound_play(const Sample *sample)
{
    __disable_irq();
    play_position = sample->samples;
    play_left = sample->length;
    __enable_irq();
}

extern "C" void TC4_Handler(void)
{
    TC4->COUNT16.INTFLAG.reg = TC_INTFLAG_MC0;
    if (play_left != 0) {
        TCC0->CCBUF[PWM_CHANNEL].reg = *play_position;
        play_position++;
        play_left--;
    } else {
        TCC0->CCBUF[PWM_CHANNEL].reg = 0;
    }
}
