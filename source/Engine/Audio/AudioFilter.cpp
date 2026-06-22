#include <Engine/Audio/AudioFilter.h>

#include <climits>

AudioFilter::AudioFilter() {
	SetFilterType(FILTER_TYPE_LOW_PASS);
}

AudioFilter::AudioFilter(int filterType) {
	SetFilterType(filterType);
}

void AudioFilter::SetFilterType(int filterType) {
	FilterType = filterType;

	if (FilterType == FILTER_TYPE_HIGH_PASS) {
		NormalizedFreq = 1.0 / 8.0;
	}
	else {
		NormalizedFreq = 1.0 / 64.0; // Good for low pass
	}

	CalculateCoeffs();
}

void AudioFilter::CalculateCoeffs() {
	// normalized frequency has been precalculated as fc/fs
	double theta = 2.0 * M_PI * NormalizedFreq;
	double d = 0.5 * (1.0 / Quality) * sin(theta);
	double beta = 0.5 * ((1.0 - d) / (1.0 + d));
	double gamma = (0.5 + beta) * cos(theta);

	Zx[0] = 0;
	Zx[1] = 0;
	Zy[0] = 0;
	Zy[1] = 0;

	ZxF[0] = 0;
	ZxF[1] = 0;
	ZyF[0] = 0;
	ZyF[1] = 0;

	if (FilterType == FILTER_TYPE_LOW_PASS) {
		A0 = 0.5 * (0.5 + beta - gamma);
		A1 = 0.5 + beta - gamma;
	}
	else {
		A0 = 0.5 * (0.5 + beta + gamma);
		A1 = -(0.5 + beta + gamma);
	}

	A2 = A0;
	B1 = -2.0 * gamma;
	B2 = 2.0 * beta;
}
Sint16 AudioFilter::ProcessSample(Sint16 inSample, int channel) {
	int idx0 = 2 * channel;
	int idx1 = idx0 + 1;

	Sint32 outSample = (Sint32)((A0 * inSample) + (A1 * Zx[idx0]) + (A2 * Zx[idx1]) -
		(B1 * Zy[idx0]) - (B2 * Zy[idx1]));

	Zx[idx1] = Zx[idx0];
	Zx[idx0] = inSample;
	Zy[idx1] = Zy[idx0];
	Zy[idx0] = outSample;

	if (outSample < SHRT_MIN) {
		outSample = SHRT_MIN;
	}
	else if (outSample > SHRT_MAX) {
		outSample = SHRT_MAX;
	}

	return (Sint16)(inSample * (1.0 - Amount) + outSample * Gain * Amount);
}
float AudioFilter::ProcessSampleFloat(float inSample, int channel) {
	int idx0 = 2 * channel;
	int idx1 = idx0 + 1;

	float outSample = (float)((A0 * inSample) + (A1 * ZxF[idx0]) + (A2 * ZxF[idx1]) -
		(B1 * ZyF[idx0]) - (B2 * ZyF[idx1]));

	ZxF[idx1] = ZxF[idx0];
	ZxF[idx0] = inSample;
	ZyF[idx1] = ZyF[idx0];
	ZyF[idx0] = outSample;

	if (outSample < 0.0) {
		outSample = 0.0;
	}
	else if (outSample > 1.0) {
		outSample = 1.0;
	}

	return (float)(inSample * (1.0 - Amount) + outSample * Gain * Amount);
}
