// The pad the title reads, fed by the touch controls and by a physical pad.
//
// The overlay sends an absolute state on every touch event -- a button mask,
// two triggers and two sticks -- so a dropped event cannot leave a button
// held down. The look area is different: it sends movement, and so does the
// gyroscope.
//
// Look: the movement is an angle. So many degrees a pixel is the player's
// setting (the app works it out from the screen's density, so a centimetre
// of glass turns the view the same on every phone), and the degrees go to
// the title's view as they are (mouse_look.h): the same swipe turns the view
// by the same angle at any frame rate, however fast it was made, and a slow
// one is not lost. Until 27 November 2026 the finger's speed was a
// deflection of the right stick, smoothed over several frames: the title's
// dead zone, response curve, acceleration and turn rate all stood between
// the finger and the view, and a swipe of one length turned it anything
// from nothing to its whole angle by how fast it was made.
//
// Where the title is not working a view out (a menu, an executable whose
// view has not been found) the degrees still become a stick, as the mouse's
// do on Windows (kernel/input.cpp): the rate that turns that far in the
// frame, beyond the title's dead zone, with no smoothing. In Advanced
// Warfare's campaign they become that stick beside the angle too, for what a
// level turns by the stick and not by the view (mouse_look.h, StickIsTurn):
// T_AimAssist_TurnByStick of title.h says which executable that is, and the
// others are compiled as they were.
#ifdef MW2_ANDROID

#include "android.h"
#include "../log.h"
#include "../mouse_look.h"
#include "../tap_latch.h"
#include "../title.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace
{
    using Clock = std::chrono::steady_clock;

    struct Source
    {
        std::mutex lock;
        android::input::Pad pad;
        tap_latch::Latch latch;     // the buttons and triggers of `pad`, and the taps between two reads
        bool connected = false;
    };

    // A new state from the source's own thread: kept as it is for the sticks,
    // and through the latch for the buttons and the triggers (tap_latch.h).
    // The caller holds the source's lock.
    void Store(Source& source, const android::input::Pad& pad, bool remember = true)
    {
        source.pad = pad;
        source.latch.Write({ pad.buttons, pad.leftTrigger, pad.rightTrigger }, remember);
    }

    // What the title is handed from a source at this read: its state, and the
    // buttons and triggers that were pressed and let go since the read before.
    // The caller holds the source's lock.
    android::input::Pad Take(Source& source, Clock::time_point now)
    {
        android::input::Pad pad = source.pad;
        const tap_latch::State state = source.latch.Read(now);
        pad.buttons = state.buttons;
        pad.leftTrigger = state.leftTrigger;
        pad.rightTrigger = state.rightTrigger;
        return pad;
    }

    Source g_touch;                     // the on-screen controls
    Source g_hardware[4];               // physical pads, as the app numbers them
    std::atomic<bool> g_hardwareEnabled{ true };

    // ---- the look area and the gyroscope ----------------------------------
    std::mutex g_lookLock;
    float g_degreesX = 0.03f, g_degreesY = 0.03f;   // degrees a pixel
    float g_sightsFactor = 1.0f;                    // of that, while aiming
    int g_gyroMode = 0;                             // 0 off, 1 always, 2 while aiming
    std::atomic<float> g_aimShare{ 1.0f };          // of a right stick's turn and the gyroscope's, while aiming
    // Past gpad_button_deadzone (0.13) the left trigger is pulled, and the
    // sights are up or coming up.
    constexpr uint8_t kAimTrigger = 33;
    // The left trigger at the last poll: whether it was past that.
    std::atomic<bool> g_aiming{ false };

    // What the stick has still to turn, for a title not taking angles: the
    // title's own numbers, which are Modern Warfare 3's and its neighbours'
    // (kernel/input.cpp has where they are from).
    constexpr float kDeadZone = 0.2f, kDeadZoneTop = 0.01f;
    constexpr float kTurnAcross[2] = { 260.0f, 90.0f };     // from the hip, down the sights
    constexpr float kTurnUpDown[2] = { 90.0f, 55.0f };
    constexpr float kCarrySeconds = 0.05f;
    struct
    {
        float right = 0, down = 0;      // degrees not turned yet
        Clock::time_point read{};
        bool reading = false;           // `read` is a time
        bool turning = false;           // the last read moved the stick,
        int16_t x = 0, y = 0;           // to here
    } g_stick;

    // The gyroscope's share of that stick. A phone lying still is not still
    // to its sensor: on an AYN Thor on a table the view's turn by it was
    // 0.0001 to 0.002 degrees a frame, its sign changing from frame to
    // frame (GyroLook in the app already scales anything under a degree a
    // second down towards nothing, so it is not more). Onto the stick every
    // such amount became a push to the dead zone's edge, to one side and
    // then the other, 2,400 to 3,000 times a minute: nothing for the view,
    // which turns by what is beyond the dead zone, but a wobble for a scene
    // that reads the stick itself. So the gyroscope reaches the stick only
    // while its own rate, smoothed over a tenth of a second, is a hand's:
    // until then its turns are held (and fade, so the noise does not add
    // up), and given with the first frame that is. The angle it hands a
    // title's view (mouse_look.h) is not held: there the noise is a turn of
    // a few thousandths of a degree, as small as it is.
    constexpr float kGyroMoving = 0.25f;    // degrees a second of the view's, smoothed: the phone is being turned,
    constexpr float kGyroStill = 0.125f;    // and below this it is still again
    constexpr float kGyroSmooth = 0.1f;     // seconds the rate is smoothed over
    constexpr float kGyroRemembered = 1.0f; // and no more than this is remembered of it, so a quick turn's end is still in a fifth of a second
    constexpr float kGyroFade = 0.25f;      // seconds what is held fades over while the phone is still
    struct
    {
        float right = 0, down = 0;          // degrees since the last frame
        float heldRight = 0, heldDown = 0;  // degrees held while still
        float rateRight = 0, rateDown = 0;  // degrees a second, smoothed
        bool moving = false;
    } g_gyro;
    // An owed stick (OwedStick) for less than this is none: a twentieth of a
    // degree still to turn, which the vehicle turns on by anyway once let go,
    // and what the gyroscope's noise taken back by the scene would ask for.
    constexpr float kOwedLeast = 0.005f;

    // A turn in degrees, to the title's view where it is taking one and to
    // the stick where it is not, or where the stick is wanted as well.
    void Turn(float right, float down, long long when, bool gyroscope = false)
    {
        static const bool trace = diag::Flag("MW2_TRACE_LOOK");
        if (trace) LOGI("look: turn %.4f %.4f made at %.2f ms", right, down, double(when) / 1e6);
        if (mouse_look::Taking())
        {
            mouse_look::TurnExactly(right, down, when);
#ifndef T_AimAssist_TurnByStick
            return;
#endif
        }
        std::lock_guard lock(g_lookLock);
        if (gyroscope)
        {
            g_gyro.right += right;
            g_gyro.down += down;
            return;
        }
        g_stick.right += right;
        g_stick.down += down;
    }

    // The gyroscope's turns since the last frame, onto the stick's or held
    // (g_gyro). `fresh`: the first frame, or the first after a pause, which
    // starts from still. The caller holds g_lookLock.
    void GyroFrame(float seconds, bool fresh)
    {
        const float right = g_gyro.right, down = g_gyro.down;
        if (fresh) g_gyro = {};
        g_gyro.right = g_gyro.down = 0;
        const float smooth = 1.0f - std::exp(-seconds / kGyroSmooth);
        g_gyro.rateRight += (right / seconds - g_gyro.rateRight) * smooth;
        g_gyro.rateDown += (down / seconds - g_gyro.rateDown) * smooth;
        const float rate = std::hypot(g_gyro.rateRight, g_gyro.rateDown);
        g_gyro.moving = rate >= (g_gyro.moving ? kGyroStill : kGyroMoving);
        if (rate > kGyroRemembered)
        {
            g_gyro.rateRight *= kGyroRemembered / rate;
            g_gyro.rateDown *= kGyroRemembered / rate;
        }
        if (g_gyro.moving)
        {
            g_stick.right += g_gyro.heldRight + right;
            g_stick.down += g_gyro.heldDown + down;
            g_gyro.heldRight = g_gyro.heldDown = 0;
            return;
        }
        const float fade = std::exp(-seconds / kGyroFade);
        g_gyro.heldRight = g_gyro.heldRight * fade + right;
        g_gyro.heldDown = g_gyro.heldDown * fade + down;
    }

    // The stick that turns the view by what is waiting, over the frame this
    // read is for. Called from the title's poll, which is where the title's
    // own clock is.
    void UpdateLook(android::input::Pad& out)
    {
        std::lock_guard lock(g_lookLock);
        const auto now = Clock::now();
        const float since = g_stick.reading ? std::chrono::duration<float>(now - g_stick.read).count() : 0.0f;
#ifdef T_AimAssist_TurnByStick
        // Where the view has the same turn as an angle, the stick is for
        // what a level turns by the stick alone, and the view is told at
        // every read whether to leave the stick it is handed (mouse_look.h).
        const bool angleToo = mouse_look::Taking();
        bool stickIsTurn = false;
        struct Tell
        {
            const bool& is;
            ~Tell() { mouse_look::StickIsTurn(is); }
        } tell{ stickIsTurn };
#else
        constexpr bool angleToo = false;
        [[maybe_unused]] bool stickIsTurn = false;
#endif
        auto merge = [&]
        {
            // A stick the player is holding over (a pad's, or the one on the
            // screen) stays as it is and turns both, as it did before the
            // finger's turn was on the stick at all: the gyroscope beside a
            // pad's stick is not that stick's end.
            if (angleToo && std::hypot(float(out.rightX), float(out.rightY)) > kDeadZone * 32767.0f) return;
            // Added to the right stick rather than replacing it, so a player
            // using both is not fighting them.
            out.rightX = int16_t(std::clamp<int32_t>(int32_t(out.rightX) + g_stick.x, -32768, 32767));
            out.rightY = int16_t(std::clamp<int32_t>(int32_t(out.rightY) + g_stick.y, -32768, 32767));
            stickIsTurn = angleToo;
        };
        // The title asks for every user's state one after another, and may
        // ask twice a frame: the later reads answer as the first did, and
        // what came between them waits for the next frame.
        if (g_stick.reading && since < 0.002f)
        {
            if (g_stick.turning) merge();
            return;
        }
        // The first read, or the first after a pause: the frame is not as
        // long as the pause was.
        const bool fresh = !g_stick.reading || since >= 0.25f;
        const float seconds = fresh ? 1.0f / 60.0f : since;
        GyroFrame(seconds, fresh);
        g_stick.reading = true;
        g_stick.read = now;
        g_stick.turning = false;
#ifdef T_AIM_TURN_OWED
        // A scene that holds the view to what it steers has the stick for
        // what it took back of the finger's turns, until it has turned by
        // them itself (mouse_look.h), and none for the finger's speed.
        float owedX, owedY;
        if (angleToo && mouse_look::OwedStick(owedX, owedY))
        {
            g_stick.right = g_stick.down = 0;
            const float asked = std::hypot(owedX, owedY);
            if (asked < kOwedLeast) return;
            const float stick =
                (kDeadZone + (1.0f - kDeadZone - kDeadZoneTop) * std::min(asked, 1.0f)) * 32767.0f / asked;
            g_stick.x = int16_t(std::lround(owedX * stick));
            g_stick.y = int16_t(std::lround(owedY * stick));
            g_stick.turning = true;
            merge();
            return;
        }
#endif
        if (g_stick.right == 0.0f && g_stick.down == 0.0f) return;

        // The stick these degrees ask for, as a part of what a full one
        // turns in the frame: past 1 when the finger is quicker than that,
        // and the rest waits, a twentieth of a second of full stick at most.
        const int sights = g_aiming.load(std::memory_order_relaxed) ? 1 : 0;
        const float across = (angleToo ? mouse_look::kStickTurn : kTurnAcross[sights]) * seconds;
        const float upDown = (angleToo ? mouse_look::kStickTurn : kTurnUpDown[sights]) * seconds;
        float x = g_stick.right / across, y = g_stick.down / upDown;
        const float asked = std::hypot(x, y);
        const float given = std::min(asked, 1.0f);
        x /= asked;
        y /= asked;
        const float carried = std::min(asked - given, kCarrySeconds / seconds);
        g_stick.right = x * carried * across;
        g_stick.down = y * carried * upDown;

        // Onto the stick beyond the dead zone. The guest's Y axis points up.
        const float stick = (kDeadZone + (1.0f - kDeadZone - kDeadZoneTop) * given) * 32767.0f;
        g_stick.x = int16_t(std::lround(x * stick));
        g_stick.y = int16_t(std::lround(-y * stick));
        g_stick.turning = true;
        merge();
    }

    void Merge(android::input::Pad& into, const android::input::Pad& from)
    {
        into.buttons |= from.buttons;
        into.leftTrigger = std::max(into.leftTrigger, from.leftTrigger);
        into.rightTrigger = std::max(into.rightTrigger, from.rightTrigger);
        auto stronger = [](int16_t a, int16_t b) { return std::abs(int(a)) >= std::abs(int(b)) ? a : b; };
        into.leftX = stronger(into.leftX, from.leftX);
        into.leftY = stronger(into.leftY, from.leftY);
        into.rightX = stronger(into.rightX, from.rightX);
        into.rightY = stronger(into.rightY, from.rightY);
    }

    // The right stick of a player who is aiming, at `share` of the turn it asks for. The title takes
    // kDeadZone off a stick as dead, so it is what lies beyond that which is scaled: a share of the whole
    // deflection would put a light push under the dead zone and turn nothing by it. The direction stays
    // as it is, a push inside the dead zone is left alone, and nothing goes past a full stick, so a share
    // above 1 is a full turn for less of a push and never a faster one than the title's own.
    void ScaleStick(int16_t& stickX, int16_t& stickY, float share)
    {
        if (share == 1.0f) return;
        const float x = float(stickX) / 32767.0f, y = float(stickY) / 32767.0f;
        const float length = std::hypot(x, y);
        if (length <= kDeadZone) return;
        const float beyond = (std::min(length, 1.0f) - kDeadZone) * share;
        const float scale = std::min(kDeadZone + beyond, 1.0f) / length * 32767.0f;
        stickX = int16_t(std::lround(x * scale));
        stickY = int16_t(std::lround(y * scale));
    }

    // Set by jni.cpp so a motor can reach the app.
    void (*g_rumble)(uint32_t user, uint16_t low, uint16_t high) = nullptr;
}

namespace android::input::detail
{
    void SetRumbleSink(void (*sink)(uint32_t, uint16_t, uint16_t)) { g_rumble = sink; }
}

void android::input::SetTouchPad(const Pad& pad)
{
    std::lock_guard lock(g_touch.lock);
    Store(g_touch, pad);
    g_touch.connected = true;
}

void android::input::AddLook(float dx, float dy, long long when)
{
    float right, down;
    {
        std::lock_guard lock(g_lookLock);
        const float factor = g_aiming.load(std::memory_order_relaxed) ? g_sightsFactor : 1.0f;
        right = dx * g_degreesX * factor;
        down = dy * g_degreesY * factor;
    }
    Turn(right, down, when);
}

void android::input::AddGyro(float right, float down, long long when)
{
    float share = 1.0f;
    {
        std::lock_guard lock(g_lookLock);
        const bool aiming = g_aiming.load(std::memory_order_relaxed);
        if (g_gyroMode == 0 || (g_gyroMode == 2 && !aiming)) return;
        if (aiming) share = g_aimShare.load(std::memory_order_relaxed);
    }
    Turn(right * share, down * share, when, true);
}

void android::input::ClearLook()
{
    // The view stops with the finger: what the stick had still to turn is
    // not turned after it has gone.
    std::lock_guard lock(g_lookLock);
    g_stick.right = g_stick.down = 0;
}

void android::input::SetLookSettings(float degreesX, float degreesY, float sightsFactor, int gyroMode)
{
    std::lock_guard lock(g_lookLock);
    g_degreesX = std::clamp(degreesX, 0.0f, 10.0f);
    g_degreesY = std::clamp(degreesY, 0.0f, 10.0f);
    g_sightsFactor = std::clamp(sightsFactor, 0.05f, 4.0f);
    g_gyroMode = std::clamp(gyroMode, 0, 2);
}

void android::input::SetAimShare(float share)
{
    g_aimShare.store(std::clamp(share, 0.25f, 1.5f), std::memory_order_relaxed);
}

void android::input::SetHardwarePad(uint32_t user, const Pad& pad)
{
    if (user >= 4) return;
    std::lock_guard lock(g_hardware[user].lock);
    // A pad switched off is not read: what it is pressed with meanwhile is not
    // a tap to be found when it is switched on again.
    Store(g_hardware[user], pad, HardwarePadEnabled());
    g_hardware[user].connected = true;
}

void android::input::SetHardwarePadConnected(uint32_t user, bool connected)
{
    if (user >= 4) return;
    std::lock_guard lock(g_hardware[user].lock);
    g_hardware[user].connected = connected;
    if (!connected)
    {
        g_hardware[user].pad = Pad{};
        g_hardware[user].latch.Clear();
    }
    LOGI("input: physical pad %u %s", user, connected ? "connected" : "gone");
}

void android::input::SetHardwarePadEnabled(bool enabled)
{
    g_hardwareEnabled.store(enabled, std::memory_order_relaxed);
    LOGI("input: physical pads %s", enabled ? "on" : "off");
}

bool android::input::HardwarePadEnabled() { return g_hardwareEnabled.load(std::memory_order_relaxed); }

bool android::input::Connected(uint32_t user)
{
    if (user == 0) return true;   // the touch controls are always there
    if (user >= 4 || !HardwarePadEnabled()) return false;
    std::lock_guard lock(g_hardware[user].lock);
    return g_hardware[user].connected;
}

bool android::input::Poll(uint32_t user, Pad& out)
{
    out = Pad{};
    if (user >= 4) return false;

    // Each source answers with the buttons and triggers pressed and let go
    // since its last read as well as the ones that are down (tap_latch.h): a
    // tap shorter than the title's frame is a press all the same.
    const auto now = Clock::now();
    bool any = false;
    if (user == 0)
    {
        std::lock_guard lock(g_touch.lock);
        if (g_touch.connected) { out = Take(g_touch, now); any = true; }
    }
    if (HardwarePadEnabled())
    {
        std::lock_guard lock(g_hardware[user].lock);
        if (g_hardware[user].connected)
        {
            const Pad pad = Take(g_hardware[user], now);
            if (any) Merge(out, pad);
            else     out = pad;
            any = true;
        }
    }
    // Before the finger's turn and the gyroscope's are put on the stick: each has its own share while aiming.
    if (out.leftTrigger > kAimTrigger)
        ScaleStick(out.rightX, out.rightY, g_aimShare.load(std::memory_order_relaxed));
    // User 0 always answers: the touch controls stand in for a pad, and a
    // title told "no controller" on user 0 stops at its "reconnect the
    // controller" screen.
    if (user == 0)
    {
        g_aiming.store(out.leftTrigger > kAimTrigger, std::memory_order_relaxed);
        // MW2_TRACE_LOOK: when the triggers were first seen pulled and let go, on the clock the
        // touch events' times are on (uptime), so tools/aim_fire.py can set them beside a touch.
        static const bool trace = diag::Flag("MW2_TRACE_LOOK");
        if (trace)
        {
            static bool left = false, right = false;
            const bool nowLeft = out.leftTrigger > 33, nowRight = out.rightTrigger > 33;
            if (nowLeft != left || nowRight != right)
            {
                left = nowLeft;
                right = nowRight;
                LOGI("trigger: lt %d rt %d at %.2f ms", nowLeft ? 1 : 0, nowRight ? 1 : 0,
                     std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count());
            }
            // The buttons, when one goes down or comes up: what a scene makes of a press is the scene's
            // (a level may have taken the weapons away), and this says the title was handed it.
            static uint16_t buttons = 0;
            if (out.buttons != buttons)
            {
                buttons = out.buttons;
                LOGI("buttons: %04X at %.2f ms", unsigned(buttons),
                     std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count());
            }
            // The left stick and its click (sprint), when the click changes or the stick moves by an eighth:
            // tools/move_stick.py.
            static int lastX = 0, lastY = 0;
            static bool click = false;
            const bool nowClick = (out.buttons & 0x0040) != 0;
            if (nowClick != click || std::abs(int(out.leftX) - lastX) >= 4096 || std::abs(int(out.leftY) - lastY) >= 4096)
            {
                click = nowClick;
                lastX = out.leftX;
                lastY = out.leftY;
                LOGI("stick: lx %d ly %d l3 %d at %.2f ms", int(out.leftX), int(out.leftY), nowClick ? 1 : 0,
                     std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count());
            }
        }
        UpdateLook(out);
        if (trace)
        {
            // The right stick the title is handed, a finger's turn on it included, when it moves by an
            // eighth: what a scene that is steered by the stick and not by the view takes.
            static int lastX = 0, lastY = 0;
            if (std::abs(int(out.rightX) - lastX) >= 4096 || std::abs(int(out.rightY) - lastY) >= 4096)
            {
                lastX = out.rightX;
                lastY = out.rightY;
                LOGI("stick: rx %d ry %d at %.2f ms", int(out.rightX), int(out.rightY),
                     std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count());
            }
        }
        any = true;
    }
    return any;
}

void android::input::Rumble(uint32_t user, uint16_t low, uint16_t high)
{
    if (g_rumble) g_rumble(user, low, high);
}

#endif  // MW2_ANDROID
