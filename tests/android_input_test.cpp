// The pad the title reads on Android (runtime/android/input.cpp), driven as the app drives it and read as the
// title reads it, on a host: the real file, with the log and the title's view stubbed.
//
// A press that begins and ends between two reads of the pad is a press (runtime/tap_latch.h):
//   * a tap between two reads is seen once, at the next read, and the read after is up;
//   * a button held across three reads is seen three times and not a fourth: nothing is stretched after it;
//   * a button that goes down, up and down again between two reads ends down, and two taps between two reads are one;
//   * a trigger is the same at the point where it counts as pulled; below it, nothing is seen;
//   * a physical pad goes through the same rule, user by user; one that is switched off or gone leaves no tap behind;
//   * the sticks are what they are at the read: a stick pushed and let go between two reads is not seen;
//   * with no input, nothing is reported.
// And the share a right stick and the gyroscope have while the left trigger is held (SetAimShare).
// Before the latch these failed: a read gave the state at that moment, whatever came and went before it.
#include "android/android.h"

#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <thread>
#include <utility>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

// What input.cpp needs and a desktop test does not have.
namespace mw2log { void AndroidWrite(char, const char*, ...) {} }
namespace mouse_look
{
    bool g_taking = false;              // the title's view takes degrees,
    float g_right = 0, g_down = 0;      // and was given these
    bool Taking() { return g_taking; }
    void TurnExactly(float right, float down, long long) { g_right += right; g_down += down; }
    void StickIsTurn(bool) {}
    bool OwedStick(float&, float&) { return false; }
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

    constexpr uint16_t A = android::input::kA, B = android::input::kB, Up = android::input::kDpadUp;

    // One read of the pad as the title makes it, a frame after the last: a pause longer than the answer to a
    // second ask in the same frame (tap_latch.h's kSameRead).
    Pad Read(uint32_t user = 0)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
        Pad pad;
        android::input::Poll(user, pad);
        return pad;
    }

    void Touch(uint16_t buttons, uint8_t lt = 0, uint8_t rt = 0, int16_t lx = 0, int16_t ly = 0)
    {
        Pad pad;
        pad.buttons = buttons;
        pad.leftTrigger = lt;
        pad.rightTrigger = rt;
        pad.leftX = lx;
        pad.leftY = ly;
        android::input::SetTouchPad(pad);
    }

    void HardwarePad(uint32_t user, uint16_t buttons, uint8_t rt = 0)
    {
        Pad pad;
        pad.buttons = buttons;
        pad.rightTrigger = rt;
        android::input::SetHardwarePad(user, pad);
    }

    // Nothing down and nothing owed: two reads that find the pad at rest.
    void Settle()
    {
        Touch(0);
        Read();
        Read();
    }
}

int main()
{
    // No input at all: the touch pad answers for user 0 with everything at rest, however often it is read.
    for (int i = 0; i < 3; i++)
    {
        const Pad pad = Read();
        CHECK(pad.buttons == 0 && pad.leftTrigger == 0 && pad.rightTrigger == 0);
        CHECK(pad.leftX == 0 && pad.leftY == 0 && pad.rightX == 0 && pad.rightY == 0);
    }
    Settle();
    for (int i = 0; i < 3; i++) CHECK(Read().buttons == 0);

    // A press and a release between two reads is seen once.
    Settle();
    Touch(A);
    Touch(0);
    CHECK(Read().buttons == A);
    CHECK(Read().buttons == 0);
    CHECK(Read().buttons == 0);

    // Held across three reads: seen three times, and not a fourth after the release.
    Settle();
    Touch(A);
    int seen = 0;
    for (int i = 0; i < 3; i++) seen += (Read().buttons & A) != 0;
    Touch(0);
    seen += (Read().buttons & A) != 0;
    seen += (Read().buttons & A) != 0;
    CHECK(seen == 3);

    // Released after a read that saw it held, with another state sent while it was down in between: still no
    // stretch (only a button's coming down is remembered).
    Settle();
    Touch(A);
    CHECK(Read().buttons == A);
    Touch(A, 0, 0, 100, 0);     // a finger moved on the stick while A was held
    Touch(0);
    CHECK(Read().buttons == 0);

    // Down, up and down again between two reads: it ends down, and is held until it is let go.
    Settle();
    Touch(A);
    Touch(0);
    Touch(A);
    CHECK(Read().buttons == A);
    CHECK(Read().buttons == A);
    Touch(0);
    CHECK(Read().buttons == 0);

    // Two taps between two reads are one.
    Settle();
    Touch(A);
    Touch(0);
    Touch(A);
    Touch(0);
    seen = 0;
    for (int i = 0; i < 4; i++) seen += (Read().buttons & A) != 0;
    CHECK(seen == 1);

    // Two buttons, one tapped between two reads and one held: each as it is.
    Settle();
    Touch(B);
    CHECK(Read().buttons == B);
    Touch(B | A);
    Touch(B);
    CHECK(Read().buttons == (B | A));
    CHECK(Read().buttons == B);
    Touch(0);
    CHECK(Read().buttons == 0);

    // The D-pad is buttons.
    Settle();
    Touch(Up);
    Touch(0);
    CHECK(Read().buttons == Up);
    CHECK(Read().buttons == 0);

    // The right trigger (fire): a pull and a release between two reads is seen once, at its strongest.
    Settle();
    Touch(0, 0, 255);
    Touch(0, 0, 0);
    Pad pad = Read();
    CHECK(pad.rightTrigger == 255 && pad.leftTrigger == 0);
    CHECK(Read().rightTrigger == 0);
    // The left trigger (aim) too.
    Touch(0, 255, 0);
    Touch(0, 0, 0);
    CHECK(Read().leftTrigger == 255);
    CHECK(Read().leftTrigger == 0);
    // Held across three reads: three, not four.
    Settle();
    Touch(0, 0, 255);
    seen = 0;
    for (int i = 0; i < 3; i++) seen += Read().rightTrigger == 255;
    Touch(0, 0, 0);
    seen += Read().rightTrigger != 0;
    seen += Read().rightTrigger != 0;
    CHECK(seen == 3);
    // A pull that did not reach the point where it counts is not seen; one that went through it is, at its peak.
    Settle();
    Touch(0, 0, 20);
    Touch(0, 0, 0);
    CHECK(Read().rightTrigger == 0);
    Touch(0, 0, 40);
    Touch(0, 0, 180);
    Touch(0, 0, 10);
    CHECK(Read().rightTrigger == 180);
    CHECK(Read().rightTrigger == 10);     // what it is now: below the point, but the pad's own value
    Touch(0, 0, 0);
    // Let go slowly while it was held at the last read: what it is now, no peak from before.
    Settle();
    Touch(0, 0, 255);
    CHECK(Read().rightTrigger == 255);
    Touch(0, 0, 100);
    CHECK(Read().rightTrigger == 100);
    Touch(0, 0, 0);
    CHECK(Read().rightTrigger == 0);

    // Sticks are not latched.
    Settle();
    Touch(0, 0, 0, 20000, -20000);
    Touch(0);
    pad = Read();
    CHECK(pad.leftX == 0 && pad.leftY == 0);
    Touch(0, 0, 0, 20000, -20000);
    pad = Read();
    CHECK(pad.leftX == 20000 && pad.leftY == -20000);
    Touch(0);
    CHECK(Read().leftX == 0);

    // A physical pad goes through the same rule, on its own user.
    Settle();
    android::input::SetHardwarePadConnected(1, true);
    HardwarePad(1, A);
    HardwarePad(1, 0);
    CHECK(Read(1).buttons == A);
    CHECK(Read(1).buttons == 0);
    HardwarePad(1, 0, 255);
    HardwarePad(1, 0, 0);
    CHECK(Read(1).rightTrigger == 255);
    CHECK(Read(1).rightTrigger == 0);
    // On user 0 beside the touch controls: merged, each source with its own taps.
    android::input::SetHardwarePadConnected(0, true);
    HardwarePad(0, B);
    HardwarePad(0, 0);
    Touch(A);
    Touch(0);
    CHECK(Read().buttons == (A | B));
    CHECK(Read().buttons == 0);
    // Held on the pad across three reads.
    HardwarePad(0, B);
    seen = 0;
    for (int i = 0; i < 3; i++) seen += (Read().buttons & B) != 0;
    HardwarePad(0, 0);
    seen += (Read().buttons & B) != 0;
    CHECK(seen == 3);
    // A pad that is switched off is not read, and what was pressed on it meanwhile is not found when it is back.
    android::input::SetHardwarePadEnabled(false);
    HardwarePad(0, B);
    HardwarePad(0, 0);
    android::input::SetHardwarePadEnabled(true);
    CHECK(Read().buttons == 0);
    // One that goes away with a tap waiting leaves none.
    HardwarePad(0, B);
    HardwarePad(0, 0);
    android::input::SetHardwarePadConnected(0, false);
    android::input::SetHardwarePadConnected(0, true);
    CHECK(Read().buttons == 0);
    android::input::SetHardwarePadConnected(0, false);
    android::input::SetHardwarePadConnected(1, false);
    Settle();
    CHECK(Read().buttons == 0);

    // ---- the share of the right stick's turn while aiming (SetAimShare) ----
    auto stick = [](int16_t x, int16_t y, uint8_t aim, uint32_t user = 1)
    {
        Pad made;
        made.rightX = x;
        made.rightY = y;
        made.leftX = 12345;
        made.leftTrigger = aim;
        if (user == 0) android::input::SetTouchPad(made);
        else           android::input::SetHardwarePad(user, made);
        return Read(user);
    };
    auto near = [](int value, double part) { return std::abs(value - part * 32767.0) <= 2.0; };
    android::input::SetHardwarePadConnected(1, true);
    // As it is by default, and at a share of 1: to the last bit, diagonals past a full stick too.
    for (int pass = 0; pass < 2; pass++)
    {
        for (int16_t x : { int16_t(-32768), int16_t(-9001), int16_t(0), int16_t(7000), int16_t(32767) })
        {
            pad = stick(x, 32767, 255);
            CHECK(pad.rightX == x && pad.rightY == 32767);
        }
        android::input::SetAimShare(1.0f);
    }
    // Half: what is beyond the title's dead zone (0.2) is halved, only while the trigger is past its own.
    android::input::SetAimShare(0.5f);
    CHECK(stick(32767, 0, 0).rightX == 32767);
    CHECK(stick(32767, 0, 33).rightX == 32767);
    CHECK(near(stick(32767, 0, 34).rightX, 0.6));
    CHECK(near(stick(-32768, 0, 255).rightX, -0.6));
    CHECK(near(stick(0, 19660, 255).rightY, 0.4));
    CHECK(stick(32767, 0, 255).leftX == 12345);
    // Inside the dead zone it is left alone, and there is no step at its edge.
    CHECK(stick(6000, 0, 255).rightX == 6000);
    CHECK(near(stick(6560, 0, 255).rightX, 0.2001));
    // The direction is kept, and a diagonal past a full stick counts as a full one.
    pad = stick(16384, 8192, 255);
    CHECK(std::abs(pad.rightX - 2 * pad.rightY) <= 2);
    pad = stick(32767, 32767, 255);
    CHECK(std::abs(std::hypot(pad.rightX, pad.rightY) - 0.6 * 32767) <= 2 && pad.rightX == pad.rightY);
    // One and a half: more turn for a push, never past a full stick.
    android::input::SetAimShare(1.5f);
    CHECK(near(stick(16384, 0, 255).rightX, 0.65));
    CHECK(stick(32767, 0, 255).rightX == 32767);
    CHECK(near(stick(-32768, 0, 255).rightX, -1.0));
    // Out of range is the nearest end.
    android::input::SetAimShare(0.0f);
    CHECK(near(stick(32767, 0, 255).rightX, 0.4));
    android::input::SetAimShare(99.0f);
    CHECK(near(stick(16384, 0, 255).rightX, 0.65));
    android::input::SetHardwarePadConnected(1, false);

    // The on-screen right stick takes it too.
    android::input::SetAimShare(0.5f);
    CHECK(near(stick(32767, 0, 255, 0).rightX, 0.6));
    CHECK(stick(32767, 0, 0, 0).rightX == 32767);

    // The view's turns in degrees, where the title takes them: the gyroscope has the share while aiming, a
    // finger has only its own (SetLookSettings), and neither has one from the hip.
    Touch(0);
    Read();
    mouse_look::g_taking = true;
    auto turned = [](bool gyroscope)
    {
        mouse_look::g_right = mouse_look::g_down = 0;
        if (gyroscope) android::input::AddGyro(2.0f, -4.0f, 0);
        else           android::input::AddLook(2.0f, -4.0f, 0);
        return std::pair(mouse_look::g_right, mouse_look::g_down);
    };
    android::input::SetLookSettings(1.0f, 1.0f, 0.75f, 1);
    CHECK(turned(true) == std::pair(2.0f, -4.0f));
    CHECK(turned(false) == std::pair(2.0f, -4.0f));
    Touch(0, 255);
    Read();
    CHECK(turned(true) == std::pair(1.0f, -2.0f));
    CHECK(turned(false) == std::pair(1.5f, -3.0f));
    android::input::SetLookSettings(1.0f, 1.0f, 0.75f, 0);
    CHECK(turned(true) == std::pair(0.0f, 0.0f));
    mouse_look::g_taking = false;
    Touch(0);

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
