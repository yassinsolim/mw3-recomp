#pragma once
// MW2_MENU_FPS: how many frames a second a menu is drawn at, at most.
//
// A front-end menu, a paused campaign, or a game under the app's own menu
// needs no 60 or 120 frames a second, and drawing them is what keeps a
// handheld warm while nobody plays. Unset or 0, nothing is held.
//
// A menu is told by what is drawn: no frame with the world in it for
// kAfterNs. One frame without it says nothing -- some levels present the
// interface over the last world pass on better than half their frames
// (renderer_frame.cpp) -- and the first frame with it ends the hold, so play
// never starts under one. A pause menu and Black Ops' front end have a world
// behind them and are told by the title: its own cl_paused (T_DATA_PausedDvar)
// and the front end's fastfile (kernel::AtFrontEnd). The app's menu is told by
// the app (SetOverlay). These hold the game only where nobody else plays in it.
//
// The hold is a sleep in the title's present (d3d_hooks.cpp), counted from
// when the last frame was due, so a late wake-up is not added to every frame
// after it.
#include <atomic>
#include <cstdint>

namespace menu_rate
{
    constexpr int64_t kAfterNs = 1'500'000'000;

    // What is held now, from what the renderer and the app have told.
    class Policy
    {
    public:
        // The renderer finished a frame, with the world in it or not.
        void Frame(bool world, int64_t nowNs)
        {
            if (world) without_.store(0, std::memory_order_relaxed);
            else if (!without_.load(std::memory_order_relaxed)) without_.store(nowNs, std::memory_order_relaxed);
        }
        void SetOverlay(bool open) { overlay_.store(open, std::memory_order_relaxed); }

        // The rate to hold the title to, or 0 for none. `limit` is the frame
        // rate it runs at already (0: no limit): a hold never raises it.
        // `menu` is the title's word that it is paused or at its front end.
        uint32_t Rate(uint32_t asked, uint32_t limit, bool menu, bool othersPlay, int64_t nowNs) const
        {
            if (!asked || (limit && limit <= asked)) return 0;
            const int64_t since = without_.load(std::memory_order_relaxed);
            if (since && nowNs - since >= kAfterNs) return asked;
            return (menu || overlay_.load(std::memory_order_relaxed)) && !othersPlay ? asked : 0;
        }

    private:
        std::atomic<int64_t> without_{ 0 };   // since when no frame had the world in it, or 0
        std::atomic<bool> overlay_{ false };
    };

    // When the present is let go: the presenting thread's own.
    class Hold
    {
    public:
        // Until when to sleep, or 0 for not at all.
        int64_t Until(uint32_t rate, int64_t nowNs)
        {
            if (!rate)
            {
                due_ = 0;
                return 0;
            }
            const int64_t period = 1'000'000'000 / int64_t(rate);
            if (nowNs >= due_)
            {
                due_ = nowNs + period;
                return 0;
            }
            const int64_t until = due_;
            due_ += period;
            return until;
        }

    private:
        int64_t due_ = 0;
    };

    inline Policy g_policy;
    inline std::atomic<bool> g_held{ false };   // whether the last present was under a hold
}
