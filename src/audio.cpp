// See audio.h.
//
// Copyright (C) 2026 Scarab contributors. GPL-2.0-or-later.
#include "audio.h"
#include "log.h"
#include "private_tv/tv_sound.h"
static tv_pcm::sink privateSound;

#include <algorithm>
#include <cmath>

namespace scarab
{
bool Audio::open(double core_rate, int latency_ms)
{
	if (!SDL_WasInit(SDL_INIT_AUDIO) && SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
	{
		logf("No sound: %s", SDL_GetError());
		return false;
	}
	SDL_AudioSpec want{}, have{};
	want.freq = 48000;
	want.format = AUDIO_F32SYS;
	want.channels = 2;
	want.samples = 512;
	if (tv_pcm::enabled()) {
		out_rate_ = 48000;
		core_rate_ = core_rate > 0 ? core_rate : 44100.0;
		target_ = std::clamp(latency_ms,16,500) / 1000.0;
		return privateSound.start(48000);
	}
	device_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
	if (!device_)
	{
		logf("No sound: %s", SDL_GetError());
		return false;
	}
	out_rate_ = have.freq;
	core_rate_ = core_rate > 0 ? core_rate : 44100.0;
	target_ = std::clamp(latency_ms, 16, 500) / 1000.0;
	SDL_PauseAudioDevice(device_, 0);
	logf("Sound: %d Hz, target latency %d ms", out_rate_, int(target_ * 1000));
	return true;
}

void Audio::close()
{
	privateSound.stop();
	if (device_)
		SDL_CloseAudioDevice(device_);
	device_ = 0;
}

void Audio::set_core_rate(double rate)
{
	if (rate > 0)
		core_rate_ = rate;
}

void Audio::pause(bool p)
{
	if (device_)
		SDL_PauseAudioDevice(device_, p ? 1 : 0);
	if (p)
		clear();
}

void Audio::clear()
{
	privateSound.clear();
	if (device_)
		SDL_ClearQueuedAudio(device_);
}

double Audio::queued() const
{
	if (tv_pcm::enabled()) return privateSound.queued() / 192000.0;
	if (!device_)
		return 0.0;
	return double(SDL_GetQueuedAudioSize(device_)) / (double(out_rate_) * 2.0 * sizeof(float));
}

void Audio::push(const int16_t *stereo, size_t frames)
{
	if ((!device_ && !tv_pcm::enabled()) || !frames)
		return;
	// Too much queued (after a stall, or while fast-forwarding): drop this batch.
	const double q = queued();
	if (q > target_ * 3.0)
		return;
	// Dynamic rate control: up to 0.5% faster or slower to steer the queue to its target.
	const double error = std::clamp((target_ - q) / target_, -1.0, 1.0);
	const double ratio = core_rate_ / (double(out_rate_) * (1.0 + 0.005 * error));
	const float gain = muted_ ? 0.0f : volume_ / 32768.0f;

	buffer_.clear();
	buffer_.reserve(size_t(double(frames) / ratio) * 2 + 8);
	// Linear interpolation between consecutive input frames.
	size_t i = 0;
	double phase = phase_;
	int16_t prev[2] = {last_[0], last_[1]};
	while (i < frames)
	{
		const int16_t *cur = stereo + i * 2;
		const float t = float(phase);
		buffer_.push_back((float(prev[0]) + (float(cur[0]) - float(prev[0])) * t) * gain);
		buffer_.push_back((float(prev[1]) + (float(cur[1]) - float(prev[1])) * t) * gain);
		phase += ratio;
		while (phase >= 1.0 && i < frames)
		{
			prev[0] = stereo[i * 2];
			prev[1] = stereo[i * 2 + 1];
			phase -= 1.0;
			i++;
		}
	}
	phase_ = phase;
	last_[0] = prev[0];
	last_[1] = prev[1];
	if (tv_pcm::enabled()) {
		std::vector<int16_t> samples(buffer_.size());
		std::transform(buffer_.begin(),buffer_.end(),samples.begin(),[](float v){
			return int16_t(std::clamp(v,-1.f,1.f)*32767.f);
		});
		privateSound.put(samples.data(),int(samples.size()*sizeof(int16_t)));
		return;
	}
	SDL_QueueAudio(device_, buffer_.data(), Uint32(buffer_.size() * sizeof(float)));
}
} // namespace scarab
