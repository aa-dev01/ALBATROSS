#pragma once
#include <stdint.h>

// Private ABI for the single, synchronous diagnostic engine.
struct AlbHost {
    void *port;
    void (*irq)(void *, uint64_t ns, unsigned level);
    void (*window)(void *, uint32_t id, uint64_t ns);
    uint64_t stop, period;
};
struct AlbEngine {
    void (*sync)(uint64_t ns);
    void (*reset)(uint64_t ns, unsigned device, unsigned line, unsigned level);
    uint64_t (*access)(uint64_t ns, uint64_t addr, unsigned size, unsigned write, uint64_t *data);
};
typedef const struct AlbEngine *(*AlbOpen)(struct AlbHost);
