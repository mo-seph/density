// Reassembles System Exclusive messages from a MIDI byte stream. Portable and header-only, so
// board drivers (also in the hardware-test build, which leaves lib/core out) and the browser
// Hal can share it. Fixed size, no heap.
//
//   SysExAssembler<kMaxSysEx> sx;
//   for each byte b of the stream (USB-MIDI packets already unpacked to bytes):
//       if (sx.feed(b)) use(sx.data(), sx.size());   // F0 ... F7, valid until the next feed
//
// Rules (MIDI 1.0):
//   - F0 starts a message (an unfinished one before it is dropped as truncated).
//   - Real-time bytes F8-FF may appear anywhere, even inside a message: they are ignored.
//   - F7 ends it. Any other status byte (80-EF, F1-F6) inside a message ends it without F7:
//     the message is dropped as truncated.
//   - A message longer than N bytes is dropped whole (oversize); the bytes up to its F7 are
//     skipped.
// Bytes outside a message are ignored: channel messages are the caller's business.
#pragma once
#include <cstddef>
#include <cstdint>

namespace density {

template <size_t N>
class SysExAssembler {
    static_assert(N >= 2, "room for F0 and F7");

public:
    // Returns true when b completed a message: data()/size() then hold it, F0 to F7.
    bool feed(uint8_t b) {
        if (b >= 0xF8) return false;   // real-time: passes through any message
        if (b == 0xF0) {
            if (state_ != Idle) ++truncated_;
            len_ = 0;
            buf_[len_++] = b;
            state_ = In;
            return false;
        }
        if (state_ == Idle) return false;
        if (b == 0xF7) {
            const bool ok = state_ == In && len_ < N;
            if (ok) buf_[len_++] = b;
            else ++oversize_;
            state_ = Idle;
            if (ok) ++complete_;
            return ok;
        }
        if (b & 0x80) {   // another status byte: the message was cut short
            ++truncated_;
            state_ = Idle;
            return false;
        }
        if (state_ == In) {
            if (len_ < N - 1) buf_[len_++] = b;   // keep room for F7
            else state_ = Overflow;
        }
        return false;
    }

    // Forget a message in progress (e.g. USB disconnected). Not counted.
    void reset() { state_ = Idle; len_ = 0; }

    bool inMessage() const { return state_ != Idle; }
    const uint8_t* data() const { return buf_; }
    size_t size() const { return len_; }

    uint32_t complete() const { return complete_; }
    uint32_t oversize() const { return oversize_; }
    uint32_t truncated() const { return truncated_; }

private:
    enum State : uint8_t { Idle, In, Overflow };
    uint8_t buf_[N] = {};
    size_t len_ = 0;
    State state_ = Idle;
    uint32_t complete_ = 0, oversize_ = 0, truncated_ = 0;
};

// A small FIFO of complete SysEx messages, for a driver that reassembles in one place and
// hands messages out in another. Fixed size: when full, push() refuses (the caller counts it).
template <size_t Slots, size_t N>
class SysExRing {
public:
    bool full() const { return count_ == Slots; }
    bool empty() const { return count_ == 0; }
    size_t count() const { return count_; }
    bool push(const uint8_t* d, size_t n) {
        if (full() || n > N) return false;
        Slot& s = slots_[(head_ + count_) % Slots];
        for (size_t i = 0; i < n; ++i) s.b[i] = d[i];
        s.n = n;
        ++count_;
        return true;
    }
    // Copies the oldest into out (if it fits in cap) and removes it. Returns its length, 0 if
    // the ring is empty or it does not fit (it is dropped either way).
    size_t pop(uint8_t* out, size_t cap) {
        if (empty()) return 0;
        const Slot& s = slots_[head_];
        size_t n = s.n <= cap ? s.n : 0;
        for (size_t i = 0; i < n; ++i) out[i] = s.b[i];
        head_ = (head_ + 1) % Slots;
        --count_;
        return n;
    }
    void clear() { head_ = count_ = 0; }

private:
    struct Slot {
        uint8_t b[N];
        size_t n;
    };
    Slot slots_[Slots] = {};
    size_t head_ = 0, count_ = 0;
};

}  // namespace density
