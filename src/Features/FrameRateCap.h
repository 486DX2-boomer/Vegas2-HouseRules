// Debug frame limiter ([FrameRateCap]), for comparing behavior at different frame rates.
//
// It has no hook of its own: MouseSensitivity's code runs once per rendered frame while in game
// and calls FrameRateCap::OnFrame(), so the cap only works while that patch is installed.
#pragma once
#include "../Core/Feature.h"

class FrameRateCap final : public Feature
{
public:
    void DescribeSettings(SettingsVisitor& v) override
    {
        v.Section("FrameRateCap", "Debug: frame rate limit for testing.");
        v.Int("Limit", s_limit, 0, 0, 1000, "Frames per second, 0 = off.");
    }

    // Called once per rendered frame; holds the frame until the next one is due.
    static void OnFrame()
    {
        int fps = s_limit;  // read once; settings can be reloaded at any time
        if (fps <= 0)
            return;
        static LARGE_INTEGER freq, last;
        if (!freq.QuadPart)
            QueryPerformanceFrequency(&freq);
        LONGLONG period = freq.QuadPart / fps;
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (last.QuadPart && now.QuadPart - last.QuadPart < period)
        {
            LONGLONG target = last.QuadPart + period;
            while (now.QuadPart < target)
            {
                if (target - now.QuadPart > freq.QuadPart / 500)  // more than 2 ms left: sleep a bit
                    Sleep(1);
                QueryPerformanceCounter(&now);
            }
        }
        last = now;
    }

private:
    static inline int s_limit;
};
