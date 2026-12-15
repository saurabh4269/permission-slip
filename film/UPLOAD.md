# YouTube upload text (draft; do not publish without the human)

> **FILL IN BEFORE UPLOAD:** replace the line marked `[FILL IN: public GitHub repo URL]` below with the
> public repo's URL once the human creates it. Nothing else needs changing.

**Title:** Permission Slip: a backdoored robot policy that still can't do the wrong job (QNX 8.0)

**Description:**
A robot's learned policy might be backdoored. Permission Slip doesn't try to find the backdoor. It
makes it powerless. On QNX 8.0, an arbiter owns the servo bus and grants authority one job at a
time ("block → tray A"). Every 50-step action chunk is checked whole before the arm moves, and a
chunk that heads for the wrong tray is refused. The same chunk is accepted after the operator
grants job B. The check is about the job, not a fixed zone.

What you're seeing (one real run, captions added):
- QNX 8.0 running in QEMU (x86_64): arbiterd (a resource manager), the untrusted policy link
  (secpol-typed in the full test), and the /dev/sts3215 servo driver talking to a servo-bus
  simulator.
- The operator screen on the arbiter's live event stream.
- A MuJoCo arm that only plays what the arbiter accepted.

Disclosures:
- Simulation + QEMU. No physical arm or Raspberry Pi in this video (the Pi 5 build and a bring-up
  checklist are in the repo).
- The policy is a scripted stand-in that behaves like a backdoored one; it is not a trained model.
- The clock is paused at a few moments so the captions can be read. Nothing is re-enacted.
- No QNX performance or timing figures are shown or claimed.

Code (Apache-2.0): [FILL IN: public GitHub repo URL]
