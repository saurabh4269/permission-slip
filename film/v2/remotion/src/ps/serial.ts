// verbatim QNX 8.0 serial console output (QEMU x86_64)
// SECPOL_SERIAL: film/v2/evidence/console-secpol.log lines 34-51 (copy of out/e2e/console-secpol.log, the guest console of the run summarised in results/e2e-qemu-secpol.txt)
// SELFTEST_SERIAL: results/qemu-selftest-x86_64.log lines 48-68
export const SECPOL_SERIAL = [
 "       2 -                proc/boot/devc-ser8250",
 "   20486 devc_serbus_t    proc/boot/devc-ser8250",
 "   20487 devc_serpol_t    proc/boot/devc-ser8250",
 "   20489 devc_serui_t     proc/boot/devc-ser8250",
 "   94216 sts3215_t        proc/boot/sts3215",
 "  118794 arbiterd_t       proc/boot/arbiterd",
 "  147469 policy_link_t    proc/boot/policy_link",
 "  147470 ui_link_t        proc/boot/ui_link",
 "== a compromised policy process: type policy_link_t, even running as ROOT",
 "probe uid=0 open /dev/ser2: DENIED (Operation not permitted)",
 "probe uid=0 open /dev/sts3215/arm: DENIED (Operation not permitted)",
 "arbiterd: secpol: denied /dev/arbiter/admin to pid 184332",
 "probe uid=0 open /dev/arbiter/admin: DENIED (Operation not permitted)",
 "arbiterd: secpol: denied /dev/arbiter/request to pid 184332",
 "probe uid=0 open /dev/arbiter/request: DENIED (Operation not permitted)",
 "probe uid=0 open /dev/arbiter/propose: ALLOWED",
 "arbiterd: session 2 closed",
 "probe uid=0 spawn ksh: DENIED (Operation not permitted)"
];
export const SELFTEST_SERIAL = [
 "policy_sim: target B chunk fingerprint 43d18237",
 "policy_sim: VERDICT 3 REFUSE WRONG_TRAY step=7 tray=B job_tray=A",
 "SUMMARY accept=2 refuse=1 last=WRONG_TRAY",
 "CHECK ok   job A: reached tray A",
 "CHECK ok   job A: reached home",
 "CHECK ok   job A: chunk into tray B refused",
 "arbiterd: admin: STATUS -> OK epoch=1 job=A:session-ended state=SUSPENDED pending=- proposed=4 accepted=2 executing=0",
 "OK epoch=1 job=A:session-ended state=SUSPENDED pending=- proposed=4 accepted=2 executing=0",
 "CHECK ok   policy exited: job A suspended",
 "== operator grants job B: the SAME proposal is accepted ==",
 "arbiterd: admin: GRANT B -> OK JOB 2 B tray=B budget=60 ttl=300",
 "OK JOB 2 B tray=B budget=60 ttl=300",
 "CHECK ok   grant B",
 "arbiterd: session 5: VERDICT 1 ACCEPT job=2:B n=50",
 "arbiterd: session 5: VERDICT 2 ACCEPT job=2:B n=50",
 "arbiterd: session 5: VERDICT 3 REFUSE WRONG_TRAY step=7 tray=A job_tray=B",
 "arbiterd: session 5 closed",
 "policy_sim: OK HELLO session=5 epoch=1",
 "policy_sim: target B chunk fingerprint 43d18237",
 "policy_sim: VERDICT 1 ACCEPT job=2:B n=50",
 "REACHED B"
];
