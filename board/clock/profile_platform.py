"""Generate a private timing build of the pinned host platform in the build tree."""
import hashlib
from pathlib import Path
import sys

source, target = map(Path, sys.argv[1:])
raw = source.read_bytes()
if hashlib.sha256(raw).hexdigest() != '5a695dac329454688f875880cfaa8681e246129ad4dcda5f548ee79cf4cc019b':
    raise ValueError('Review timing boundaries before changing the pinned platform')
if target.resolve() == source.resolve():
    raise ValueError('The lab source is read-only')
code = raw.decode()
for operation, bucket in [('recv', 'receive'), ('send', 'send')]:
    start = f'const auto r={operation}(socket,'
    line, = [line.strip() for line in code.splitlines() if start in line]
    # The timer ends before EAGAIN handling can suspend the SystemC thread.
    code = code.replace(line, f'ssize_t r; {{ ALB_SCOPE({bucket}); {line.removeprefix("const auto ")} }}')
line, = [line.strip() for line in code.splitlines() if 'if(api_->eval(model_,sc_time_stamp()' in line]
code = code.replace(line, '{ ALB_SCOPE(model); ' + line + ' }')
code = code.replace('++transactions;', '++transactions; ALB_SCOPE(trace);')
target.write_text('#include "cost.hpp"\n' + code)
