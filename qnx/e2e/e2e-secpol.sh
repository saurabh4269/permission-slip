#!/bin/ksh
# Guest side of the end-to-end run WITH the security policy (qnx/secpol/sleeper.pol).
# Every long-lived process gets a secpol type; uids as in e2e.sh.
slogger2 && waitfor /dev/slog 5
echo "== secpol: pushing /proc/boot/secpol.bin"
secpolpush && echo "secpol pushed"
on -T devc_serbus_t devc-ser8250 -I16384 -u2 -b115200 0x2f8,3 &
on -T devc_serpol_t devc-ser8250 -I16384 -u3 -b115200 0x3e8,5 &
on -T devc_serui_t  devc-ser8250 -I16384 -u4 -b115200 0x2e8,7 &
waitfor /dev/ser2 10; waitfor /dev/ser3 10; waitfor /dev/ser4 10
chown 1001:1001 /dev/ser3; chown 1002:1002 /dev/ser4; chmod 600 /dev/ser2 /dev/ser3 /dev/ser4
echo "== /dev/sts3215 owns the servo bus (type sts3215_t)"
on -T sts3215_t sts3215 -d /dev/ser2 -b 115200 -c /etc/sts3215/so101.cfg -S &
waitfor /dev/sts3215/arm 15
chmod 600 /dev/sts3215/arm
echo "== arbiterd (type arbiterd_t, sole controller of /dev/sts3215)"
on -T arbiterd_t arbiterd -c /etc/sleeper/workspace.conf -b sts3215:/dev/sts3215/arm -U 1000:1000 -v &
waitfor /dev/arbiter/admin 15
echo "== links under slm: policy_link_t (uid 1001), ui_link_t (uid 1002)"
on -T slm_t slm -vvv /proc/boot/slm-sleeper.xml &
sleep 2
slog2info | grep -E 'slm: Component .* (Spawned|set uid)'
pidin -f a_n | grep -E "arbiterd|policy_link|ui_link|sts3215|devc-ser"
echo "== a compromised policy process: type policy_link_t, even running as ROOT"
on -T policy_link_t -u 0:0 sa_probe /dev/ser2 /dev/sts3215/arm /dev/arbiter/admin /dev/arbiter/request /dev/arbiter/propose spawn
echo "== a compromised UI process: type ui_link_t, as ROOT"
on -T ui_link_t -u 0:0 sa_probe /dev/arbiter/admin /dev/sts3215/arm /dev/ser2 spawn
echo E2E_READY
PS1='operator$ ' ksh -i
