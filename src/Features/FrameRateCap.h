// Debug frame limiter ([FrameRateCap]), for comparing behavior at different frame rates.
//
// It has no hook of its own: MouseSensitivity's code runs once per rendered frame while in game
// and calls FrameRateCap::OnFrame(), so the cap only works while that patch is installed.
#pragma once
#include "../Core/Feature.h"

class FrameRateCap final : public Feature
{
public:
    FrameRateCap() : Feature("FrameRateCap", "Debug: frame rate limit for testing.", false) {}

    void Apply() override { s_limit = Enabled() ? m_limit : 0; }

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

protected:
    void DescribeOptions(OptionsVisitor& v) override
    {
        v.Int("Limit", m_limit, 60, 1, 1000, "Frames per second.");
    }

private:
    int m_limit = 0;
    static inline int s_limit;  // 0 = off
};
