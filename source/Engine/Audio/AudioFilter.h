#ifndef ENGINE_AUDIO_AUDIOFILTER_H
#define ENGINE_AUDIO_AUDIOFILTER_H

#include <Engine/Includes/Standard.h>

class AudioFilter {
private:
	// TODO: Give these better names
	double A0 = 0.0;
	double A1 = 0.0;
	double A2 = 0.0;
	double B1 = 0.0;
	double B2 = 0.0;

	Sint32 Zx[2 * 2]; // 2 per channel
	Sint32 Zy[2 * 2]; // 2 per channel
	float ZxF[2 * 2]; // 2 per channel
	float ZyF[2 * 2]; // 2 per channel

	void SetFilterType(int filterType);

public:
	enum {
		FILTER_TYPE_LOW_PASS,
		FILTER_TYPE_HIGH_PASS,
	};

	int FilterType = FILTER_TYPE_LOW_PASS;
	float Amount = 0.0;
	double Quality = 1.0;
	double Gain = 1.0;
	double NormalizedFreq = 0.0;

	AudioFilter();
	AudioFilter(int filterType);

	void CalculateCoeffs();
	Sint16 ProcessSample(Sint16 inSample, int channel);
	float ProcessSampleFloat(float inSample, int channel);
};

#endif /* ENGINE_AUDIO_AUDIOFILTER_H */
