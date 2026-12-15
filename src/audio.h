// Sound: resamples the core's audio to the device's rate, adjusting the ratio by up to
// half a percent to keep the buffer near its target (dynamic rate control), so the
// picture can follow the display's refresh without crackles or drift.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SDL.h>

namespace scarab
{
class Audio
{
public:
	bool open(double core_rate, int latency_ms);
	void close();
	void set_core_rate(double rate);
	void push(const int16_t *stereo, size_t frames);
	void set_volume(float v) { volume_ = v; }
	void set_muted(bool m) { muted_ = m; }
	void pause(bool p);
	// Queued audio, in seconds.
	double queued() const;
	double target() const { return target_; }
	bool active() const { return device_ != 0; }
	void clear();

private:
	SDL_AudioDeviceID device_ = 0;
	int out_rate_ = 48000;
	double core_rate_ = 44100.0;
	double target_ = 0.064;
	double phase_ = 0.0;
	int16_t last_[2] = {0, 0};
	float volume_ = 1.0f;
	bool muted_ = false;
	std::vector<float> buffer_;
};
} // namespace scarab
