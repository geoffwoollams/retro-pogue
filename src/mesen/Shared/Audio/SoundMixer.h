#pragma once
#include "pch.h"
#include "Shared/Interfaces/IAudioProvider.h"

// Collects what the console plays
class SoundMixer
{
public:
	void PlayAudioBuffer(int16_t* samples, uint32_t sampleCount, uint32_t sourceRate)
	{
		size_t at = Samples.size();
		Samples.insert(Samples.end(), samples, samples + sampleCount * 2);
		Rate = sourceRate;
		if(sampleCount) {
			for(IAudioProvider* provider : _providers) {
				provider->MixAudio(Samples.data() + at, sampleCount, sourceRate);
			}
		}
	}
	void StopAudio(bool clearBuffer = false) {}
	void RegisterAudioProvider(IAudioProvider* provider) { _providers.push_back(provider); }
	void UnregisterAudioProvider(IAudioProvider* provider) { _providers.erase(std::remove(_providers.begin(), _providers.end(), provider), _providers.end()); }

	vector<int16_t> Samples;
	uint32_t Rate = 0;

private:
	vector<IAudioProvider*> _providers;
};
