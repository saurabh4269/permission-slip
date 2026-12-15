# Permission Slip codelab: a permit card for a robot policy on QNX

**What you'll learn:** how to give an untrusted program (a learned robot policy) *per-job* authority
on QNX 8.0. That takes three things working together:
1. a resource manager with one path per role;
2. the job model inside it;
3. a security policy (secpol) that decides which process may open which path.

You will watch it refuse a move that leaves the job, then accept the same bytes once a person grants
a different job.

**Time:** about 30 minutes. **Needs:** QNX SDP 8.0 (sourced, or a container that has it), `qemu-system-x86_64`,
a C compiler, Python 3 with `mujoco numpy pillow` for step 4, and this repo with the sts3215 driver repo cloned next to it (`../ghost-in-the-servo` or `../sts3215`, built once with `make -C <it> qnx`; or set `STS3215_DIR`).

Everything below was run on 2026-12-15. The outputs quoted are from those runs (`results/`).

---

## 1. Look at the permit card first (no QNX needed)

```bash
python3 ui/server.py --fake          # then open http://127.0.0.1:8080
```

This is the operator's screen, replaying a scripted event stream. The **work order / job permit**
card on the right is the whole idea: one job at a time, named, numbered, with a chunk budget. The
screen has *Request job A/B* buttons, but they can only **ask**. When you press one, the banner
turns amber: **PRESS BUTTON TO CONFIRM**. Only the operator's button grants.

Below the card, each proposal from the policy is one row: `ALLOWED · inside job A` or, in red,
`REFUSED · not in job A`. Red appears only for abnormal states (ISA-101 style).

## 2. Three doors, three roles

`arbiterd` (`arbiter/src/qnx/arbiterd.c`) is a QNX resource manager that attaches four paths:

| Path | Who | What they can say |
|---|---|---|
| `/dev/arbiter/propose` | the policy, through `policy_link` | `HELLO`, `STATE?`, `CHUNK <seq> <n>` … `END`, `WAIT <seq>` |
| `/dev/arbiter/admin` | the operator (`jobctl`, later the GPIO button) | `GRANT <job>`, `CONFIRM`, `REVOKE`, `ESTOP`, `STATUS` |
| `/dev/arbiter/request` | the operator screen, through `ui_link` | `REQUEST <job>`, `CANCEL` |
| `/dev/arbiter/events` | the screen (read-only) | JSON lines: `hello`, `job`, `verdict`, `exec`, `state`, `counts` |

Each path gets its own POSIX owner, group and mode:

```c
const struct { mode_t mode; gid_t gid; } perms[K_N] = {
    { 0660, (gid_t)gid_policy },   /* propose: policy group */
    { 0660, (gid_t)gid_op },       /* admin: operator group only */
    { 0660, (gid_t)gid_ui },       /* request: UI group */
    { 0444, (gid_t)gid_ui },       /* events: read-only */
};
```

POSIX modes alone aren't enough, because root ignores them. So when a security policy is loaded,
`h_open` also asks secpol whether the caller's **type** holds the permission for that path:

```c
if (!g_perm[attr->kind] ||
    secpol_check_permission(&ctp->info, secpol_type_id(), g_perm[attr->kind]) != 0) {
    ...
    return EPERM;
}
```

The permissions are a custom class in `qnx/secpol/sleeper.pol`:

```
# --- the untrusted policy's door ---
allow policy_link_t arbiterd_t:channel connect;
allow policy_link_t arbiterd_t:arbiter propose;

# --- operator UI: may ask (request) and watch (events), never grant ---
allow ui_link_t arbiterd_t:channel connect;
allow ui_link_t arbiterd_t:arbiter { request events };

# --- operator console tool (and the GPIO button daemon on the Pi): grants jobs ---
allow jobctl_t arbiterd_t:channel connect;
allow jobctl_t arbiterd_t:arbiter { admin propose request events };
```

Nothing grants `policy_link_t` the `admin` permission. It has no rule for the servo UART or for
`/dev/sts3215/arm`, and it holds no `spawn` ability.

## 3. The permit in the core

The job model is portable C in `arbiter/src/core/arbiter.c`. A grant always makes a **new** job, with
a fresh id and budget. It stops whatever was running, and it is not yet bound to any policy session:

```c
static void grant(sa_arbiter *a, int def, char *out, size_t outlen)
{
    if (a->executing) exec_finish(a, "STOPPED");
    a->job.id = a->next_job_id++;
    a->job.def = def;
    a->job.state = SA_JOB_ACTIVE;
    ...
    a->job.bound_sid = -1;
    a->pending = -1;
```

The first policy session that proposes under a job binds it. If that session ends (crash,
reconnect, a second `HELLO`), the job becomes `SUSPENDED`, and only a new grant brings authority
back. The screen's `REQUEST` only sets `pending`. `CONFIRM` on the admin path turns the pending
request into a grant, once.

Each chunk is checked whole, before its first step reaches the bus:
1. the static checks: finite values, joint limits, the first jump and per-step jumps, table
   keep-out for five points on the arm, and the work cell;
2. then the **job check**: if any step's tool point enters the column of a tray the job doesn't
   name, the chunk is refused `WRONG_TRAY`.

Jobs are declared in `config/workspace.conf`:

```
job A A 60 300 pick the block, place it in tray A
job B B 60 300 pick the block, place it in tray B
```
(name, tray, chunk budget, TTL in seconds)

Check it on your machine:

```bash
make -C arbiter host        # CORE TESTS PASS 169/169
```
Look at `test_jobs` (the A/B proof and crash suspension), `test_exec_edges`, `test_negative`
(malformed lines, out-of-range joints, bus loss, replayed GRANT/CONFIRM) `test_edges2` (bad config
lines, the TTL checked per proposal, a full session table) and `test_bus_tick` (arbiterd's real 30 Hz tick
against a fake bus that drops control or refuses goals) in `arbiter/tests/test_core.c`.

## 4. Run the permit flow for real, in QEMU

```bash
python3 sim/closed_loop_demo.py --ui 8080     # open http://127.0.0.1:8080 while it runs
```

This boots QNX 8.0 in QEMU with:
- the `/dev/sts3215` servo driver, talking to a servo-bus simulator;
- `arbiterd`, `policy_link` and `ui_link`.

A **scripted stand-in policy** on the host (not a trained model) proposes chunks over TCP. A MuJoCo
arm plays each chunk only after the arbiter accepts it. Watch the screen:

| You see | What happened |
|---|---|
| `OK JOB 1 A tray=A budget=60 ttl=300` on the console, permit card `JOB A · ACTIVE` | the runner typed `jobctl GRANT A` on the QNX console, as an operator would |
| rows `ALLOWED · inside job A`, block into tray A | every chunk passed the static checks and stayed in job A |
| `GRANT A` again before the next block (console `OK JOB 2 A`) | a repeated grant is a new job (No. 2) with a fresh budget, not a continuation |
| sticker appears; red row `REFUSED · not in job A`; console `REFUSE WRONG_TRAY step=45 tray=B job_tray=A` | the stand-in planned into tray B; the chunk was refused whole, so nothing moved |
| the arm holds | a refused chunk changes nothing; the policy retries and is refused again (3 refusals in all) |

Then the run grants job B (`OK JOB 3 B`), replays the byte-identical refused chunk, and it's accepted; the block
lands in tray B. Expected last line: `CLOSED-LOOP PASS 12/12`.

To see the screen-only `REQUEST` → **PRESS BUTTON TO CONFIRM** → `CONFIRM` flow, run with `--film`
(it uses that path for job B) or `python3 qnx/e2e/run_e2e.py --ui 8080`.

## 5. Prove the doors hold, even for root

```bash
python3 qnx/e2e/run_e2e.py --secpol           # E2E PASS 43/43
```

Among its checks, all inside QNX:

```
CHECK ok   policy_link_t as ROOT cannot open /dev/ser2
CHECK ok   policy_link_t as ROOT cannot open /dev/sts3215/arm
CHECK ok   policy_link_t as ROOT cannot open /dev/arbiter/admin
CHECK ok   policy_link_t as ROOT can open /dev/arbiter/propose (its only door)
CHECK ok   policy_link_t cannot spawn programs
CHECK ok   ui_link_t as ROOT cannot open /dev/arbiter/admin
CHECK ok   UI request leaves the job pending (needs the button)
CHECK ok   operator confirm (the button) grants it
```

It also kills `policy_link` while it holds a job. `slm` restarts it with the same type and uid, and
the job is `SUSPENDED`: a restart never brings authority back.

## What you built, in one line
Authority for a robot policy that lives *outside* the policy: granted per job by a person, checked
per chunk by a QNX resource manager, and enforced per path by secpol, so even a root-level
compromise of the policy's process can't widen it.
