#pragma once
#include <cmath>
#include <cstdint>

class ScaleQuantizer
{
public:
    // 0: Off, 1: Chromatic, 2: Major, 3: Minor, 4: Harmonic Minor, 5: Pent Maj, 6: Pent Min
    static float snap(float midiNote, int scaleIndex, int rootNote)
    {
        if (scaleIndex <= 0 || midiNote <= 0.0f)
            return midiNote;

        static constexpr uint16_t masks[] = {
            0b111111111111, // 0: Off (unused)
            0b111111111111, // 1: Chromatic
            0b101010110101, // 2: Major (0,2,4,5,7,9,11)
            0b010110101101, // 3: Natural Minor (0,2,3,5,7,8,10)
            0b100110101101, // 4: Harmonic Minor (0,2,3,5,7,8,11)
            0b001010010101, // 5: Pentatonic Major (0,2,4,7,9)
            0b010010101001  // 6: Pentatonic Minor (0,3,5,7,10)
        };

        const uint16_t mask = (scaleIndex >= 1 && scaleIndex <= 6) ? masks[scaleIndex] : masks[1];
        const int center = static_cast<int>(std::round(midiNote));

        float bestNote = midiNote;
        float bestDist = 100.0f;

        for (int candidate = center - 6; candidate <= center + 6; ++candidate)
        {
            int degree = ((candidate - rootNote) % 12 + 12) % 12;
            if ((mask & (1u << degree)) != 0)
            {
                float dist = std::abs(midiNote - static_cast<float>(candidate));
                if (dist < bestDist)
                {
                    bestDist = dist;
                    bestNote = static_cast<float>(candidate);
                }
            }
        }
        return bestNote;
    }
};
