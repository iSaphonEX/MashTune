#pragma once
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>

class YinPitchDetector
{
public:
    void prepare(double newSampleRate, int bufferSize = 2048, int hop = 256)
    {
        sampleRate = newSampleRate;
        windowSize = bufferSize;
        hopSize = hop;
        halfSize = windowSize / 2;

        ringBuffer.assign(static_cast<size_t>(windowSize), 0.0f);
        analysisBuffer.assign(static_cast<size_t>(windowSize), 0.0f);
        yinBuffer.assign(static_cast<size_t>(halfSize), 0.0f);

        writePos = 0;
        samplesSinceLastAnalysis = 0;
        lastFrequency = 0.0f;
        lastConfidence = 0.0f;
        lastRms = 0.0f;
        voicedStreak = 0;
        medianBuf = { 0.0f, 0.0f, 0.0f };
    }

    bool pushSample(float sample, float rmsGateThreshold)
    {
        ringBuffer[static_cast<size_t>(writePos)] = sample;
        writePos = (writePos + 1) % windowSize;
        samplesSinceLastAnalysis++;

        if (samplesSinceLastAnalysis >= hopSize)
        {
            samplesSinceLastAnalysis = 0;
            analyze(rmsGateThreshold);
            return true;
        }
        return false;
    }

    float getFrequency() const { return lastFrequency; }
    float getConfidence() const { return lastConfidence; }
    float getRms() const { return lastRms; }

private:
    static float median3(float a, float b, float c)
    {
        return std::max(std::min(a, b), std::min(std::max(a, b), c));
    }

    void analyze(float rmsGateThreshold)
    {
        double sumSq = 0.0;
        for (int i = 0; i < windowSize; ++i)
        {
            float s = ringBuffer[static_cast<size_t>((writePos + i) % windowSize)];
            analysisBuffer[static_cast<size_t>(i)] = s;
            sumSq += static_cast<double>(s) * s;
        }

        lastRms = static_cast<float>(std::sqrt(sumSq / windowSize));
        if (lastRms < rmsGateThreshold)
        {
            lastFrequency = 0.0f;
            lastConfidence = 0.0f;
            voicedStreak = 0;
            return;
        }

        const int minTau = std::max(2, static_cast<int>(sampleRate / 1100.0));
        const int maxTau = std::min(halfSize - 1, static_cast<int>(sampleRate / 75.0));

        std::fill(yinBuffer.begin(), yinBuffer.end(), 0.0f);
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            float sum = 0.0f;
            for (int i = 0; i < halfSize; ++i)
            {
                float delta = analysisBuffer[static_cast<size_t>(i)]
                            - analysisBuffer[static_cast<size_t>(i + tau)];
                sum += delta * delta;
            }
            yinBuffer[static_cast<size_t>(tau)] = sum;
        }

        yinBuffer[0] = 1.0f;
        float runningSum = 0.0f;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            runningSum += yinBuffer[static_cast<size_t>(tau)];
            yinBuffer[static_cast<size_t>(tau)] = (runningSum > 1e-9f)
                ? (yinBuffer[static_cast<size_t>(tau)] * static_cast<float>(tau) / runningSum)
                : 1.0f;
        }

        constexpr float yinThreshold = 0.16f;
        int tauEstimate = -1;
        for (int tau = minTau; tau < maxTau; ++tau)
        {
            if (yinBuffer[static_cast<size_t>(tau)] < yinThreshold)
            {
                while (tau + 1 < maxTau && yinBuffer[static_cast<size_t>(tau + 1)] < yinBuffer[static_cast<size_t>(tau)])
                    ++tau;
                tauEstimate = tau;
                break;
            }
        }

        if (tauEstimate == -1)
        {
            lastFrequency = 0.0f;
            lastConfidence = 0.0f;
            voicedStreak = 0;
            return;
        }

        float betterTau = static_cast<float>(tauEstimate);
        if (tauEstimate > 1 && tauEstimate < maxTau - 1)
        {
            float s0 = yinBuffer[static_cast<size_t>(tauEstimate - 1)];
            float s1 = yinBuffer[static_cast<size_t>(tauEstimate)];
            float s2 = yinBuffer[static_cast<size_t>(tauEstimate + 1)];
            float denom = 2.0f * (2.0f * s1 - s2 - s0);
            if (std::abs(denom) > 1e-6f)
                betterTau += (s2 - s0) / denom;
        }

        const float rawFreq = static_cast<float>(sampleRate / betterTau);
        lastConfidence = std::clamp(1.0f - yinBuffer[static_cast<size_t>(tauEstimate)], 0.0f, 1.0f);

        if (voicedStreak == 0)
        {
            medianBuf = { rawFreq, rawFreq, rawFreq };
            lastFrequency = rawFreq;
        }
        else
        {
            medianBuf[0] = medianBuf[1];
            medianBuf[1] = medianBuf[2];
            medianBuf[2] = rawFreq;
            lastFrequency = (voicedStreak >= 2) ? median3(medianBuf[0], medianBuf[1], medianBuf[2]) : rawFreq;
        }
        ++voicedStreak;
    }

    double sampleRate = 44100.0;
    int windowSize = 2048;
    int halfSize = 1024;
    int hopSize = 256;

    std::vector<float> ringBuffer;
    std::vector<float> analysisBuffer;
    std::vector<float> yinBuffer;

    int writePos = 0;
    int samplesSinceLastAnalysis = 0;
    float lastFrequency = 0.0f;
    float lastConfidence = 0.0f;
    float lastRms = 0.0f;

    int voicedStreak = 0;
    std::array<float, 3> medianBuf { 0.0f, 0.0f, 0.0f };
};
