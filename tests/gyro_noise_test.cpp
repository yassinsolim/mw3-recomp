// The gyroscope's noise and the right stick on Android (runtime/android/input.cpp), driven as the app drives it and
// read as the title reads it, on a host: the real file, with the log and the title's view stubbed.
//
// A phone lying still is not still to its gyroscope. Every turn the gyroscope handed the runtime went onto the
// right stick, and any turn at all is a stick at the dead zone's edge (a fifth of the way), so a phone on a table
// pushed the stick a fifth of the way to one side and then the other, thousands of times a minute (an AYN Thor,
// Ghosts' campaign: "rx 10 ry -6561", "rx -6 ry 6635"). Here:
//   * that Thor's own turns, from its log (gyro_noise_thor.inc), move the stick at no read;
//   * nor does a sensor's noise as its datasheet gives it, with a bias, through the app's taper (GyroLook), at
//     sensitivity 1, 2 and 4 (the app's highest);
//   * a slow deliberate turn (a degree a second, noise and all) moves the stick within a few frames, the right
//     way at every read after, and a quick one at once and further;
//   * when the turn ends the stick is back at rest within a third of a second, and stays there;
//   * a finger's turn moves the stick at the next read, however small, as before;
// and, built as a title whose view takes the turn as an angle as well (GYRO_NOISE_ANGLE: T_AimAssist_TurnByStick,
// T_AIM_TURN_OWED, MW3's campaign):
//   * the Thor's turns move no stick there either;
//   * a stick owed for a turn of a few thousandths of a degree is none, and one for more is as it was.
// Before the change the Thor's turns, the datasheet's noise and the smallest owed stick moved it.
#include "android/android.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <random>
#include <thread>

// What input.cpp needs and a desktop test does not have.
namespace
{
    float g_owedX = 0, g_owedY = 0;
    bool g_owing = false;
}
namespace mw2log { void AndroidWrite(char, const char*, ...) {} }
namespace mouse_look
{
#ifdef GYRO_NOISE_ANGLE
    bool Taking() { return true; }
#else
    bool Taking() { return false; }
#endif
    void TurnExactly(float, float, long long) {}
    void StickIsTurn(bool) {}
    bool OwedStick(float& x, float& y)
    {
        x = g_owedX;
        y = g_owedY;
        return g_owing;
    }
}

namespace
{
    using android::input::Pad;
    int g_checks = 0, g_failures = 0;

    void Check(bool ok, const char* what, int line)
    {
        g_checks++;
        if (ok) return;
        g_failures++;
        std::fprintf(stderr, "FAIL (line %d): %s\n", line, what);
    }
#define CHECK(x) Check((x), #x, __LINE__)

    const short kThor[][2] = {
#include "gyro_noise_thor.inc"
    };

    constexpr float kFrame = 0.008f;     // seconds a frame: the Thor's log's median was 8.5 ms
    constexpr float kSample = 0.005f;    // seconds between the app's gyroscope samples (200 a second)
    constexpr int kEdge = int(0.2f * 32767.0f) - 2;

    long long Nanos()
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
    }

    // A frame later, the pad as the title reads it.
    Pad Read()
    {
        std::this_thread::sleep_for(std::chrono::microseconds(int(kFrame * 1e6f)));
        Pad pad;
        android::input::Poll(0, pad);
        return pad;
    }

    bool Moved(const Pad& pad) { return pad.rightX != 0 || pad.rightY != 0; }

    // The phone as GyroLook in the app turns it into the view's: the gyroscope's rate in degrees a second about
    // the screen's vertical and its left-to-right axis, a sample's worth, scaled down towards nothing below a
    // degree a second (TouchLook.kt), then by the sensitivity.
    struct Phone
    {
        std::mt19937 random{ 20261223 };
        float noise = 0;                  // degrees a second, each axis, one standard deviation
        float biasRight = 0, biasDown = 0; // degrees a second the sensor reads when still
        float sensitivity = 1;
        float turnRight = 0;              // degrees a second the hand turns it
        float carried = 0;                // seconds of the frame the next sample is into

        // The samples of one frame, handed to the runtime.
        void Frame()
        {
            std::normal_distribution<float> normal(0.0f, 1.0f);
            for (carried += kFrame; carried >= kSample; carried -= kSample)
            {
                float right = turnRight + biasRight + noise * normal(random);
                float down = biasDown + noise * normal(random);
                const float rate = std::hypot(right, down);
                if (rate < 1.0f)
                {
                    right *= rate;
                    down *= rate;
                }
                android::input::AddGyro(right * kSample * sensitivity, down * kSample * sensitivity, Nanos());
            }
        }
    };

    // Reads with nothing handed until the stick has nothing left over from the case before.
    void Settle()
    {
        for (int i = 0; i < 60; i++) Read();
    }

    // That Thor, frame by frame, its turns as they reached the runtime.
    int ThorMoves()
    {
        int moved = 0;
        for (const auto& turn : kThor)
        {
            android::input::AddGyro(turn[0] * 1e-4f, turn[1] * 1e-4f, Nanos());
            if (Moved(Read())) moved++;
        }
        return moved;
    }

    // Seconds of a phone's noise: the reads that moved the stick.
    int NoiseMoves(Phone& phone, float seconds)
    {
        int moved = 0;
        for (float t = 0; t < seconds; t += kFrame)
        {
            phone.Frame();
            if (Moved(Read())) moved++;
        }
        return moved;
    }

    // A datasheet's still sensor: ~0.003-0.007 degrees a second per root hertz (BMI160 0.007, LSM6DSO 0.0038,
    // ICM-42688-P 0.0028) is 0.03-0.07 over the ~100 Hz a game rotation vector at 200 Hz keeps; this takes 0.1,
    // and a bias left over of 0.05 and 0.03.
    Phone Still(float sensitivity)
    {
        Phone phone;
        phone.noise = 0.1f;
        phone.biasRight = 0.05f;
        phone.biasDown = -0.03f;
        phone.sensitivity = sensitivity;
        return phone;
    }

    void TestThor()
    {
        Settle();
        const int moved = ThorMoves();
        std::printf("Thor lying still, %d frames: the stick moved at %d reads\n", int(std::size(kThor)), moved);
        CHECK(moved == 0);
    }

#ifndef GYRO_NOISE_ANGLE
    void TestDatasheetNoise()
    {
        for (float sensitivity : { 1.0f, 2.0f, 4.0f })
        {
            Settle();
            Phone phone = Still(sensitivity);
            const int moved = NoiseMoves(phone, 3.0f);
            std::printf("datasheet noise, sensitivity %.0f, 3 s: the stick moved at %d reads\n", sensitivity, moved);
            CHECK(moved == 0);
        }
    }

    // A hand turning the phone at `rate` degrees a second, through the noise, for half a second and then still:
    // reads until the stick moved, whether it was the right way at every read after, and reads after the turn
    // ended until it was at rest for good.
    void Turn(float rate, int& start, bool& rightWay, int& stop, int& furthest)
    {
        Settle();
        Phone phone = Still(1.0f);
        phone.turnRight = rate;
        start = -1;
        rightWay = true;
        furthest = 0;
        for (int i = 0; i < int(0.5f / kFrame); i++)
        {
            phone.Frame();
            const Pad pad = Read();
            if (start < 0 && Moved(pad)) start = i;
            if (start >= 0) rightWay = rightWay && pad.rightX > std::abs(int(pad.rightY));
            furthest = std::max(furthest, int(pad.rightX));
        }
        phone.turnRight = 0;
        stop = 0;
        for (int i = 0; i < int(1.5f / kFrame); i++)
        {
            phone.Frame();
            if (Moved(Read())) stop = i + 1;
        }
    }

    void TestRealTurns()
    {
        int start, stop, furthest;
        bool rightWay;
        Turn(1.0f, start, rightWay, stop, furthest);
        std::printf("1 deg/s turn: stick from read %d, the right way after: %d, at rest %d reads after the end\n", start,
            rightWay, stop);
        CHECK(start >= 0 && start * kFrame <= 0.06f);
        CHECK(rightWay);
        CHECK(stop * kFrame <= 0.3f);

        Turn(60.0f, start, rightWay, stop, furthest);
        std::printf("60 deg/s turn: stick from read %d (furthest %d), the right way after: %d, at rest %d reads after "
                    "the end\n",
            start, furthest, rightWay, stop);
        CHECK(start == 0);
        CHECK(rightWay);
        CHECK(furthest > int(0.3f * 32767.0f));
        CHECK(stop * kFrame <= 0.3f);
    }

    void TestFinger()
    {
        Settle();
        android::input::AddLook(0.01f, 0.0f, Nanos());
        const Pad pad = Read();
        std::printf("finger, a hundredth of a degree: stick %d\n", pad.rightX);
        CHECK(pad.rightX >= kEdge);
        android::input::ClearLook();
    }
#else
    void TestOwed()
    {
        Settle();
        g_owing = true;
        g_owedX = 0.002f;
        g_owedY = 0.0f;
        const Pad tiny = Read();
        g_owedX = 0.3f;
        const Pad some = Read();
        g_owing = false;
        const int expected = int(std::lround((0.2f + 0.79f * 0.3f) * 32767.0f));
        std::printf("owed 0.002 of a full stick: %d %d; owed 0.3: %d (expected %d)\n", tiny.rightX, tiny.rightY,
            some.rightX, expected);
        CHECK(!Moved(tiny));
        CHECK(std::abs(some.rightX - expected) <= 1 && some.rightY == 0);
    }
#endif
}

int main()
{
    android::input::SetLookSettings(1.0f, 1.0f, 1.0f, 1);
    TestThor();
#ifndef GYRO_NOISE_ANGLE
    TestDatasheetNoise();
    TestRealTurns();
    TestFinger();
#else
    TestOwed();
#endif
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
