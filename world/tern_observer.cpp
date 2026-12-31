#include "tern_observer.hpp"

namespace albatross::panel {
std::optional<SpiObservation> spiObservation(const Tape& tape) {
    return matchArchive(tape, {TERN_clean_WORD,TERN_clean_PS}, {TERN_lost_WORD,TERN_lost_PS});
}
}
