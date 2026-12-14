#pragma once
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>

class YinPitchDetector
{
public:
    void prepare(double newSampleRate)
    {
        sampleRate = newSampleRate;
        decimFactor = (sampleRate > 64000.0) ? 4 : 2;
        detSampleRate = sampleRate / static_cast<double>(decimFactor);

        // ~34.8 мс окно и ~2.9 мс шаг при 44.1 кГц (в 3 раза быстрее по CPU)
        windowSize = 768;
        halfSize   = windowSize / 2;
        hopSize    = 64;

        ringBuffer.assign(static_cast<size_t>(windowSize), 0.0f);
        analysisBuffer.assign(static_cast<size_t>(windowSize), 0.0f);
        yinBuffer.assign(static_cast<size_t>(halfSize), 0.0f);

        // 1-полюсный ФВЧ (75 Гц) — убирает саб-низ
        constexpr float twoPi = 6.28318530718f;
        const float rc = 1.0f / (twoPi * 75.0f);
        const float dt = 1.0f / static_cast<float>(sampleRate);
        hpAlpha = rc / (rc + dt);

        // 2-полюсный ФНЧ Баттерворта (1200 Гц) — антиалиасинг + отсечка шипящих
        const float w0 = twoPi * 1200.0f / static_cast<float>(sampleRate);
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

        decimCounter = 0;
        writePos = 0;
        samplesSinceLastAnalysis = 0;
        lastFrequency = 0.0f;
        lastConfidence = 0.0f;
        lastRms = 0.0f;
        voicedStreak = 0;
        medianBuf = { 0.0f, 0.0f, 0.0f };
    }

    int getLookaheadSamples() const
    {
        return (halfSize + hopSize) * decimFactor;
    }

    bool pushSample(float sample, float rmsGateThreshold)
    {
        const float hpOut = hpAlpha * (hpPrevOut + sample - hpPrevIn);
        hpPrevIn = sample;
        hpPrevOut = hpOut;

        const float filtered = lpB0 * hpOut + lpZ1;
        lpZ1 = lpB1 * hpOut - lpA1 * filtered + lpZ2;
        lpZ2 = lpB2 * hpOut - lpA2 * filtered;

        bool analyzed = false;
        if (decimCounter == 0)
        {
            ringBuffer[static_cast<size_t>(writePos)] = filtered;
            writePos = (writePos + 1) % windowSize;
            samplesSinceLastAnalysis++;

            if (samplesSinceLastAnalysis >= hopSize)
            {
                samplesSinceLastAnalysis = 0;
                analyze(rmsGateThreshold);
                analyzed = true;
            }
        }

        decimCounter = (decimCounter + 1) % decimFactor;
        return analyzed;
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

        // Диапазон вокала: 70..1050 Гц
        const int minTau = std::max(2, static_cast<int>(detSampleRate / 1050.0));
        const int maxTau = std::min(halfSize - 1, static_cast<int>(detSampleRate / 70.0));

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

        constexpr float yinThreshold = 0.15f;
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

        // Запасной поиск глобального минимума для хриплых и высоких нот
        if (tauEstimate == -1)
        {
            int bestTau = -1;
            float bestVal = 0.26f;
            for (int tau = minTau; tau < maxTau; ++tau)
            {
                if (yinBuffer[static_cast<size_t>(tau)] < bestVal)
                {
                    bestVal = yinBuffer[static_cast<size_t>(tau)];
                    bestTau = tau;
                }
            }
            tauEstimate = bestTau;
        }

        if (tauEstimate == -1)
        {
            lastFrequency = 0.0f;
            lastConfidence = 0.0f;
            voicedStreak = 0;
            return;
        }

        // Аккуратная защита от ложного захвата 2-й гармоники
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
            if (minVal < 0.30f * yinBuffer[static_cast<size_t>(tauEstimate)])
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

        const float rawFreq = static_cast<float>(detSampleRate / betterTau);
        lastConfidence = std::clamp(1.0f - yinBuffer[static_cast<size_t>(tauEstimate)], 0.0f, 1.0f);

        // Быстрый 3-точечный медианный фильтр без стартовой задержки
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
    double detSampleRate = 22050.0;
    int decimFactor = 2;
    int decimCounter = 0;

    int windowSize = 768;
    int halfSize = 384;
    int hopSize = 64;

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
    std::array<float, 3> medianBuf { 0.0f, 0.0f, 0.0f };
};
