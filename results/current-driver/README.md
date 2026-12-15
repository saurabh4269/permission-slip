# Re-run against the current sts3215 driver (2026-12-15, 18:35–18:48 IST)

Asked for by the sts3215 project (18:40 IST): their driver changed today (gripper
step measured from the previous goal, strict text-API numbers, devctl size checks), and our e2e
images package their binary directly. So we cloned both repos fresh, side by side, built the driver
from the sts3215 commit `4ebb8d4` (`make qnx-inner`, 0 warnings; binary sha256 starts `cf87caad1cfcc22d`),
and ran everything from the clone of this repo at `905f83c`.
sts3215 HEAD later moved to `eeec3ad`; `git diff 4ebb8d4 eeec3ad -- src include config Makefile` is
empty, so this is the same driver.

| File | Result |
|---|---|
| [qemu-selftest-x86_64.log](qemu-selftest-x86_64.log) | `CORE TESTS PASS 124/124`, `SELFTEST PASS 30/30` |
| [e2e-qemu.txt](e2e-qemu.txt) | `E2E PASS 31/31`, driver refused none of arbiterd's goals |
| [e2e-qemu-secpol.txt](e2e-qemu-secpol.txt) | `E2E PASS 43/43`, driver refused none of arbiterd's goals |
| [closed-loop.txt](closed-loop.txt) | `CLOSED-LOOP PASS 12/12`, 0 driver refusals |

Our driver config is still `config/so101-sleeper.cfg` (gripper `max_step=2000`). No change was needed
in this repo. No timing figures are recorded.
