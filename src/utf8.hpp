#pragma once
#include <cstdint>
#include <cstddef>

// ─────────────────────────────────────────────────────────────
//  Minimal streaming UTF-8 decoder
//  Feed one byte at a time; codepoint is emitted when complete.
// ─────────────────────────────────────────────────────────────
struct UTF8Decoder {
    uint32_t codepoint = 0;
    int      remaining = 0;   // continuation bytes still expected

    // Returns true when a full codepoint is ready in `codepoint`.
    bool feed(uint8_t byte) {
        if (remaining > 0) {
            if ((byte & 0xC0) == 0x80) {
                codepoint = (codepoint << 6) | (byte & 0x3F);
                --remaining;
                return remaining == 0;
            }
            // Invalid continuation — reset and treat as new start
            remaining = 0;
        }

        if ((byte & 0x80) == 0) {          // 0xxxxxxx — ASCII
            codepoint = byte;
            return true;
        } else if ((byte & 0xE0) == 0xC0) { // 110xxxxx — 2-byte
            codepoint = byte & 0x1F;
            remaining = 1;
        } else if ((byte & 0xF0) == 0xE0) { // 1110xxxx — 3-byte
            codepoint = byte & 0x0F;
            remaining = 2;
        } else if ((byte & 0xF8) == 0xF0) { // 11110xxx — 4-byte
            codepoint = byte & 0x07;
            remaining = 3;
        } else {
            // Invalid lead byte — emit replacement character
            codepoint = 0xFFFD;
            remaining = 0;
            return true;
        }
        return false;
    }

    void reset() { codepoint = 0; remaining = 0; }
};
