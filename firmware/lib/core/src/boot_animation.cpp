#include "boot_animation.h"
#include "color.h"

namespace density {

namespace {
float smoothstep01(float x) {
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    return x * x * (3.0f - 2.0f * x);
}
}  // namespace

BootAnimation::BootAnimation(Hal& hal, uint8_t numLit, float brightness, bool enabled)
    : hal_(hal),
      numLit_(numLit > kMaxPads ? kMaxPads : numLit),
      brightness_(brightness),
      state_(enabled && numLit > 0 ? State::Waiting : State::Done) {}

float BootAnimation::blockWidth(uint8_t numLit) {
    const float w = float(numLit) / 5.0f;
    return w < kMinWidth ? kMinWidth : (w > kMaxWidth ? kMaxWidth : w);
}

Hsv BootAnimation::color(uint8_t p, uint8_t numLit, uint32_t tMs) {
    if (numLit == 0 || p >= numLit || tMs >= kDurationMs) return Hsv{0, 0, 0};
    // Full brightness within `plateau` pads of the centre, then a smooth fall to 0 over kEdge.
    const float plateau = (blockWidth(numLit) - 1.0f) * 0.5f;
    const float reach = plateau + kEdge;
    // The centre runs from `reach` before pad 0 to `reach` after the last pad: dark at both ends.
    const float from = -reach, to = float(numLit - 1) + reach;
    const float centre = from + (to - from) * float(tMs) / float(kDurationMs);
    float d = float(p) - centre;
    if (d < 0) d = -d;
    const float v = d <= plateau ? 1.0f : smoothstep01(1.0f - (d - plateau) / kEdge);
    return Hsv{360.0f * float(p) / float(numLit), 1.0f, v};
}

void BootAnimation::showFrame(uint32_t nowMs, uint32_t tMs, bool dark) {
    uint8_t n = hal_.info().numPads;
    if (n > kMaxPads) n = kMaxPads;
    bool changed = !shown_;
    for (PadId p = 0; p < n; ++p) {
        const Rgb c = dark ? Rgb{} : hsvToRgb(color(p, numLit_, tMs), brightness_);
        if (!sameRgb(c, last_[p])) changed = true;
        last_[p] = c;
        hal_.setLed(p, c);
    }
    if (changed || uint32_t(nowMs - lastShowMs_) >= kResendMs) {
        hal_.showLeds();
        lastShowMs_ = nowMs;
        shown_ = true;
    }
}

bool BootAnimation::update(uint32_t nowMs, bool engineBooted) {
    if (state_ == State::Done) return false;
    if (state_ == State::Waiting) {
        if (!engineBooted) {
            showFrame(nowMs, 0, true);   // nothing lit before the run starts
            return true;
        }
        state_ = State::Running;
        startMs_ = nowMs;
    }
    const uint32_t t = nowMs - startMs_;
    if (t >= kDurationMs) {
        state_ = State::Done;
        return false;
    }
    showFrame(nowMs, t, false);
    return true;
}

}  // namespace density
