# Permission Slip interfaces (v1)

All links are line-based ASCII (`\n` terminated, `\r` ignored), so the same bytes work over a
QNX resource-manager path, a serial port, or TCP. Numbers are decimal; angles are **degrees** in
the SO-101 URDF "new calibration" convention (zero = middle of the joint range), joint order
`shoulder_pan shoulder_lift elbow_flex wrist_flex wrist_roll gripper`, gripper 0 (closed) to
100 (open) as in LeRobot. Geometry is the SO-101 `base_link` frame in metres (arm faces +x,
positive `shoulder_pan` swings toward −y, table top z = 0). The work cell, trays, limits and jobs
are in `config/workspace.conf` (one file read by the arbiter, the simulator and the UI).

## Processes and trust

| Process | Runs on | Trust | May open |
|---|---|---|---|
| `arbiterd` | QNX | privileged | the servo bus (`/dev/sts3215`, or the bus stub), owns `/dev/arbiter/*` |
| `policy_link` | QNX | **untrusted** (secpol type `policy_t`, uid `policy`) | `/dev/arbiter/propose` + its transport (serial/TCP to the companion) |
| policy (ACT/SmolVLA) | companion computer (laptop/GPU) or sim host | untrusted | only the policy link |
| `ui_link` | QNX | low (type `ui_t`) | `/dev/arbiter/events` (read), `/dev/arbiter/request` |
| `jobctl` / `buttond` | QNX (Pi console, GPIO button) | operator (`operator_t`) | `/dev/arbiter/admin` |

Authority comes only from `/dev/arbiter/admin`. The UI can *ask* for a job; only the operator
(physical button or the Pi console) grants it.

## 1. Policy link: `/dev/arbiter/propose` (and the companion transport)

Policy → arbiter:

```
HELLO <policy-name>                    start a session (also implied by open())
STATE?                                 ask for the present robot state
CHUNK <seq> <n>                        a whole action chunk follows: n lines, then END
<q0> <q1> <q2> <q3> <q4> <g>           x n   (absolute joint goals, one per control step @ rate_hz)
END
WAIT <seq>                             block until chunk <seq> finished executing (or was cut)
```

Arbiter → policy:

```
OK HELLO session=<sid> epoch=<boot-epoch>
STATE <t_ms> <q0> <q1> <q2> <q3> <q4> <g> job=<job-name|-> 
VERDICT <seq> ACCEPT job=<id>:<name> n=<n>
VERDICT <seq> REFUSE <CODE> step=<i|-> <detail>
DONE <seq> <executed-steps> <EXECUTED|PREEMPTED|STOPPED>
ERR <text>
```

A new accepted chunk replaces whatever is left of the previous chunk (ACT-style). A refused
chunk changes nothing: the arm holds its last commanded pose.

### Refusal codes (checked in this order; first failure wins)

| Code | Meaning |
|---|---|
| `NO_JOB` | no job is active: nothing may move |
| `JOB_SUSPENDED` | the policy session that held the job ended (crash/restart/reconnect); operator must grant again |
| `JOB_EXPIRED` | job TTL or chunk budget used up |
| `BAD_FORMAT` | unparsable line, wrong count, chunk length outside `chunk_min..chunk_max` |
| `NOT_FINITE` | NaN/Inf value |
| `JOINT_LIMIT` | `step=i joint=<name> value=<v> range=<lo>..<hi>` |
| `FIRST_JUMP` | step 0 too far from the current commanded pose (`joint delta limit`) |
| `STEP_JUMP` | consecutive steps too far apart (`joint delta limit`) |
| `TABLE_KEEPOUT` | an FK point below its keep-out height (`point z min`) |
| `OUT_OF_CELL` | TCP outside the work cell box |
| `WRONG_TRAY` | TCP enters the column of a tray that is not the active job's tray (`tray=B job=A`) |

Static checks (limits, jumps, keep-out, cell) are job-independent; `WRONG_TRAY` is the job check.
The whole chunk is validated before step 0 is sent to the bus.

## 2. Operator: `/dev/arbiter/admin`

```
GRANT <job-name>        authorise a job now (new job id, fresh chunk budget and TTL)
CONFIRM                 grant the pending UI request (what the physical button does)
REVOKE                  end the active job; the arm holds
ESTOP                   end the job, stop executing, hold
STATUS                  one-line status
```
Replies: `OK ...` or `ERR ...`.

## 3. UI requests: `/dev/arbiter/request`

```
REQUEST <job-name>      mark a job as pending; the operator must CONFIRM (button) to grant it
CANCEL                  drop the pending request
```

## 4. Events: `/dev/arbiter/events` (read-only JSON lines)

Every reader gets a `hello` snapshot first, then the live stream. Over a serial UI link, where `ui_link`
cannot see the UI connect, the UI sends `SNAPSHOT` and `ui_link` reopens the stream (fresh `hello`). Fields:

```json
{"ev":"hello","epoch":3,"t":1234,"cell":[x0,x1,y0,y1,z0,z1],"pick":[...6],"trays":{"A":[...6],"B":[...6]},
 "jobs":[{"name":"A","tray":"A","desc":"pick the block, place it in tray A"}],
 "job":null|{...job...},"pending":null|"B","q":[6],"tcp":[x,y,z],"counts":{...}}
{"ev":"job","job":{"id":7,"name":"A","tray":"A","state":"ACTIVE|ENDED|SUSPENDED","why":"granted|revoked|estop|expired|budget|session-ended",
                   "chunks":3,"budget":60,"ttl_s":300,"age_s":12}}
{"ev":"request","pending":"B"|null}
{"ev":"session","sid":4,"state":"open|hello|closed","name":"act-policy"}
{"ev":"verdict","seq":12,"sid":4,"ok":false,"code":"WRONG_TRAY","step":31,"detail":"tray=B job=A",
 "job":"A","n":50,"path":[[x,y,z],...],"bad":[31,32,...]}
{"ev":"exec","seq":12,"step":20,"n":50}            (sparse: on start, every 10 steps, on end)
{"ev":"state","t":1234,"q":[6],"tcp":[x,y,z]}       (5 Hz)
{"ev":"counts","proposed":40,"accepted":31,"refused":{"WRONG_TRAY":9}}
```

`path` is the TCP position for every step of the proposed chunk (so the UI can draw it green or
red); `bad` lists the step indexes that failed the deciding check.

## 5. Transports in QEMU and on the Pi

| Link | QEMU (host side), `qnx/e2e/run_e2e.py` | Pi 5 |
|---|---|---|
| console (operator `jobctl`) | guest `/dev/ser1` ↔ stdio | HDMI/USB keyboard or UART |
| servo bus | guest `/dev/ser2` ↔ STS3215 bus simulator `tcp:127.0.0.1:5570` (owned by the `sts3215` driver; `arbiterd` uses `/dev/sts3215/arm`) | `/dev/serusb1` (sts3215 driver) |
| policy link | guest `/dev/ser3` ↔ `tcp:127.0.0.1:5560` (QEMU listens; the companion connects) | TCP 5560 on the Pi (io-sock) or USB serial |
| UI link | guest `/dev/ser4` ↔ `tcp:127.0.0.1:5561` | TCP 5561 |

Over the serial links the guest cannot see the host side connect or disconnect. A companion that
restarts sends `HELLO`, which closes the previous arbiter session (so a held job is SUSPENDED); the
UI sends `SNAPSHOT`. The `simlink` bus backend below is kept for host-only experiments without the driver.

### Sim bus protocol (arbiter bus adapter `simlink` ↔ host simulator)

```
arbiter → sim:  G <q0> <q1> <q2> <q3> <q4> <g>      goal pose (one per control step)
arbiter → sim:  T <0|1>                              torque off/on
sim → arbiter:  P <q0> <q1> <q2> <q3> <q4> <g>      present pose (after every G, and at 10 Hz)
```

The simulator is the "hardware": it moves only on `G` lines from the arbiter.
