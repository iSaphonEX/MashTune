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

        // 1-полюсный ФВЧ (85 Гц) — убирает саб-низ и остатки бочки/баса
        constexpr float twoPi = 6.28318530718f;
        const float rc = 1.0f / (twoPi * 85.0f);
        const float dt = 1.0f / static_cast<float>(sampleRate);
        hpAlpha = rc / (rc + dt);

        // 2-полюсный ФНЧ Баттерворта (700 Гц) — подавляет шипящие и верхние гармоники
        const float w0 = twoPi * 700.0f / static_cast<float>(sampleRate);
        const float cosW0 = std::cos(w0);
        const float alpha = std::sin(w0) / (2.0f * 0.70710678f);
        const float a0 = 1.0f + alpha;
        lpB0 = ((1.0f - cosW0) * 0.5f) / a0;
        lpB1 = (1.0f - cosW0) / a0;
        lpB2 = lpB0;
        lpA1 = (-2.0f * cosW0) / a0;
        lpA2 = (1.0f - alpha) / a0;

        hpPrevIn = 0.0f;
        hpPrevOut = 0.0f;
        lpZ1 = 0.0f;
        lpZ2 = 0.0f;

        writePos = 0;
        samplesSinceLastAnalysis = 0;
        lastFrequency = 0.0f;
        lastConfidence = 0.0f;
        lastRms = 0.0f;
        voicedStreak = 0;
        medianBuf.fill(0.0f);
    }

    bool pushSample(float sample, float rmsGateThreshold)
    {
        // Полосовая фильтрация только для цепи детекции
        const float hpOut = hpAlpha * (hpPrevOut + sample - hpPrevIn);
        hpPrevIn = sample;
        hpPrevOut = hpOut;

        const float filtered = lpB0 * hpOut + lpZ1;
        lpZ1 = lpB1 * hpOut - lpA1 * filtered + lpZ2;
        lpZ2 = lpB2 * hpOut - lpA2 * filtered;

        ringBuffer[static_cast<size_t>(writePos)] = filtered;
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
    void analyze(float rmsGateThreshold)
    {
        double sumSq = 0.0;
        for (int i = 0; i < windowSize; ++i)
        {
            const float s = ringBuffer[static_cast<size_t>((writePos + i) % windowSize)];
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

        // Основной тон вокала: 80..680 Гц
        const int minTau = std::max(2, static_cast<int>(sampleRate / 680.0));
        const int maxTau = std::min(halfSize - 1, static_cast<int>(sampleRate / 80.0));

        std::fill(yinBuffer.begin(), yinBuffer.end(), 0.0f);
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            float sum = 0.0f;
            for (int i = 0; i < halfSize; ++i)
            {
                const float delta = analysisBuffer[static_cast<size_t>(i)]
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

        constexpr float yinThreshold = 0.12f;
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

        // Защита от октавных «иголок» вверх (если 2*tau даёт заметно более чистый минимум)
        const int doubleTau = tauEstimate * 2;
        if (doubleTau > minTau && doubleTau < maxTau - 2)
        {
            int bestDouble = doubleTau;
            float minVal = yinBuffer[static_cast<size_t>(doubleTau)];
            for (int t = doubleTau - 2; t <= doubleTau + 2; ++t)
            {
                if (yinBuffer[static_cast<size_t>(t)] < minVal)
                {
                    minVal = yinBuffer[static_cast<size_t>(t)];
                    bestDouble = t;
                }
            }
            if (minVal < 0.5f * yinBuffer[static_cast<size_t>(tauEstimate)])
                tauEstimate = bestDouble;
        }

        float betterTau = static_cast<float>(tauEstimate);
        if (tauEstimate > 1 && tauEstimate < maxTau - 1)
        {
            const float s0 = yinBuffer[static_cast<size_t>(tauEstimate - 1)];
            const float s1 = yinBuffer[static_cast<size_t>(tauEstimate)];
            const float s2 = yinBuffer[static_cast<size_t>(tauEstimate + 1)];
            const float denom = 2.0f * (2.0f * s1 - s2 - s0);
            if (std::abs(denom) > 1e-6f)
                betterTau += (s2 - s0) / denom;
        }

        const float rawFreq = static_cast<float>(sampleRate / betterTau);
        lastConfidence = std::clamp(1.0f - yinBuffer[static_cast<size_t>(tauEstimate)], 0.0f, 1.0f);

        // 5-точечный медианный фильтр без загрязнения стартовым выбросом
        if (voicedStreak < 5)
        {
            medianBuf[static_cast<size_t>(voicedStreak)] = rawFreq;
            ++voicedStreak;

            if (voicedStreak < 3)
            {
                lastFrequency = 0.0f;
                return;
            }

            std::array<float, 5> sorted = medianBuf;
            std::sort(sorted.begin(), sorted.begin() + voicedStreak);
            lastFrequency = sorted[static_cast<size_t>(voicedStreak / 2)];
        }
        else
        {
            for (size_t i = 0; i < 4; ++i)
                medianBuf[i] = medianBuf[i + 1];
            medianBuf[4] = rawFreq;

            std::array<float, 5> sorted = medianBuf;
            std::sort(sorted.begin(), sorted.end());
            lastFrequency = sorted[2];
        }
    }

    double sampleRate = 44100.0;
    int windowSize = 2048;
    int halfSize = 1024;
    int hopSize = 256;

    float hpAlpha = 0.98f;
    float hpPrevIn = 0.0f;
    float hpPrevOut = 0.0f;
    float lpB0 = 1.0f, lpB1 = 0.0f, lpB2 = 0.0f;
    float lpA1 = 0.0f, lpA2 = 0.0f;
    float lpZ1 = 0.0f, lpZ2 = 0.0f;

    std::vector<float> ringBuffer;
    std::vector<float> analysisBuffer;
    std::vector<float> yinBuffer;

    int writePos = 0;
    int samplesSinceLastAnalysis = 0;
    float lastFrequency = 0.0f;
    float lastConfidence = 0.0f;
    float lastRms = 0.0f;

    int voicedStreak = 0;
    std::array<float, 5> medianBuf { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
};
