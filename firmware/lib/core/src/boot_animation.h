// Start-up rainbow. Portable: no Arduino headers.
//
// When the device starts, a soft-edged block of colour runs once along the lit pads in pad
// order (pad 1 first), its hue going through the spectrum as it travels (pad i has hue
// 360 * i / numLit, so pad 1 is red). Then normal LED behaviour takes over.
//
//   - Before the engine's boot window (Engine::kBootUs) has ended, every pad is dark.
//   - The run starts in the first update() after the window and lasts kDurationMs whatever
//     the number of pads; the block is wider on a board with more pads (blockWidth()).
//   - The block starts and ends off the strip, so the first and last frames are dark.
//   - Pads numLit .. numPads-1 (no light on the board) are left dark.
//   - Colours are scaled by Config::ledBrightness like every other LED; the board driver
//     still applies gamma and its current cap.
// Only the LED output is overridden: the engine and UI run underneath (controls and MIDI
// work during the animation). The App hands the LEDs back to LedEngine with a full frame
// (LedEngine::invalidate) when update() returns false.
#pragma once
#include "density/hal.h"

namespace density {

class BootAnimation {
public:
    static constexpr uint32_t kDurationMs = 1300;   // whole run, any pad count
    static constexpr float kMinWidth = 3.0f;        // block length in pads (full-brightness part + 1)
    static constexpr float kMaxWidth = 8.0f;
    static constexpr float kEdge = 1.5f;            // soft edge, in pads, on each side
    static constexpr uint16_t kResendMs = 200;      // re-send the dark frame while waiting

    // numLit: pads 0..numLit-1 have a light. enabled = false: done at once, never touches the LEDs.
    BootAnimation(Hal& hal, uint8_t numLit, float brightness, bool enabled);

    // Call once per loop pass. Returns true while the animation owns the LEDs (it has set
    // every pad and shown the frame as needed); false once it is over, and from then on.
    bool update(uint32_t nowMs, bool engineBooted);

    bool done() const { return state_ == State::Done; }
    bool running() const { return state_ == State::Running; }

    // Length of the block in pads for a strip of numLit pads: numLit / 5, clamped to
    // kMinWidth..kMaxWidth (prototype, 20 pads: 4; Large B3, 108 lit pads: 8).
    static float blockWidth(uint8_t numLit);
    // Colour of pad p at time tMs into the run (0..kDurationMs), before ledBrightness.
    static Hsv color(uint8_t p, uint8_t numLit, uint32_t tMs);

private:
    enum class State : uint8_t { Waiting, Running, Done };
    void showFrame(uint32_t nowMs, uint32_t tMs, bool dark);

    Hal& hal_;
    uint8_t numLit_;
    float brightness_;
    State state_;
    uint32_t startMs_ = 0;
    uint32_t lastShowMs_ = 0;
    bool shown_ = false;
    Rgb last_[kMaxPads] = {};
};

}  // namespace density
