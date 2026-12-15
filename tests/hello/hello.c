/* A tiny PlayStation program for Scarab's tests: draws a shaded triangle and a square
 * that moves across the screen, reads the controller in port 1 and turns the
 * background blue while Cross is held. It talks to the hardware directly (GPU, SIO0)
 * and needs nothing from the BIOS once started.
 *
 * Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later. */
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(a))
#define REG16(a) (*(volatile uint16_t *)(a))
#define REG8(a) (*(volatile uint8_t *)(a))
#define GP0 REG32(0x1f801810)
#define GP1 REG32(0x1f801814)
#define GPUSTAT REG32(0x1f801814)
#define I_STAT REG32(0x1f801070)
#define I_MASK REG32(0x1f801074)
#define JOY_DATA REG8(0x1f801040)
#define JOY_STAT REG32(0x1f801044)
#define JOY_MODE REG16(0x1f801048)
#define JOY_CTRL REG16(0x1f80104a)
#define JOY_BAUD REG16(0x1f80104e)

/* A GPU command of up to 16 words: wait until the GPU is idle (GPUSTAT bit 26), then
 * write the whole command; the command FIFO holds 16 words. */
static void gpu(const uint32_t *words, int n)
{
	while (!(GPUSTAT & (1u << 26)))
		;
	for (int i = 0; i < n; i++)
		GP0 = words[i];
}
#define GPU(...)                                                                           \
	do                                                                                     \
	{                                                                                      \
		const uint32_t w_[] = {__VA_ARGS__};                                               \
		gpu(w_, sizeof(w_) / sizeof(w_[0]));                                               \
	} while (0)

static uint8_t exchange(uint8_t out)
{
	while (!(JOY_STAT & 1)) /* TX ready */
		;
	JOY_DATA = out;
	for (int i = 0; i < 2000 && !(JOY_STAT & 2); i++) /* RX not empty */
		;
	uint8_t in = (JOY_STAT & 2) ? JOY_DATA : 0xff;
	for (volatile int i = 0; i < 100; i++) /* let /ACK settle */
		;
	return in;
}

/* Port 1's buttons, active high (bit 14: Cross). */
static uint16_t read_pad(void)
{
	JOY_MODE = 0x000d;
	JOY_BAUD = 0x0088;
	JOY_CTRL = 0x1003; /* TX enable, /JOY1 selected */
	for (volatile int i = 0; i < 500; i++)
		;
	while (JOY_STAT & 2) /* empty the receive FIFO, which also readies the receiver */
		(void)JOY_DATA;
	(void)JOY_DATA;
	exchange(0x01);
	const uint8_t id = exchange(0x42);
	exchange(0x00);
	const uint8_t lo = exchange(0x00);
	const uint8_t hi = exchange(0x00);
	JOY_CTRL = 0;
	if (id == 0xff)
		return 0;
	return (uint16_t)~(lo | (hi << 8));
}

static void wait_vblank(void)
{
	I_STAT = ~1u;
	while (!(I_STAT & 1))
		;
}

void start(void)
{
	__asm__ volatile("mtc0 $0, $12"); /* interrupts off: the BIOS's handlers stay out */
	I_MASK = 0;

	GP1 = 0x00000000; /* reset */
	GP1 = 0x08000001; /* 320x240, NTSC, 15-bit */
	GP1 = 0x06c60260; /* horizontal display range */
	GP1 = 0x07040010; /* vertical display range */
	GP1 = 0x05000000; /* display from VRAM 0,0 */
	GPU(0xe1000400);  /* draw to the displayed area */
	GPU(0xe3000000);  /* drawing area 0,0 .. 319,239 */
	GPU(0xe403bd3f);
	GPU(0xe5000000);  /* no offset */
	GP1 = 0x03000000; /* display on */

	int x = 0, dx = 2;
	for (;;)
	{
		const uint16_t pad = read_pad();
		const int cross = (pad >> 14) & 1;
		GPU(0x02000000 | (cross ? 0x802010 : 0x101010), 0, (240u << 16) | 320u); /* clear */
		/* shaded triangle: red, green and blue corners */
		GPU(0x300000ff, (200u << 16) | 40u, 0x0000ff00, (40u << 16) | 160u, 0x00ff0000, (200u << 16) | 280u);
		GPU(0x6000ffff, (210u << 16) | (uint32_t)x, (24u << 16) | 24u); /* yellow square */
		x += dx;
		if (x <= 0 || x >= 296)
			dx = -dx;
		wait_vblank();
	}
}
