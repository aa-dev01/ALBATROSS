/* Test-only loopback. The AXI input read blocks until the next test word. */
#include "vzlab_bare.h"

int main(void) {
    vzlab_pl_init();
    for (;;) {
        const uint32_t word = vzlab_pl_read(VZLAB_PL_INPUTS);
        vzlab_pl_write(VZLAB_PL_GPIO, word);
    }
}
