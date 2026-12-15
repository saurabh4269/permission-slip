#!/bin/ksh
# Guest side of the end-to-end run. Starts the stack, then hands the console to the operator.
# uids: 1000 arbiter, 1001 policy_link, 1002 ui_link, 1003 operator (jobctl)
echo "== /dev/sts3215 owns the servo bus"
chmod 600 /dev/ser2 /dev/ser3 /dev/ser4
chown 1001:1001 /dev/ser3
chown 1002:1002 /dev/ser4
sts3215 -d /dev/ser2 -b 115200 -c /etc/sts3215/so101.cfg -S &
waitfor /dev/sts3215/arm 15
chmod 600 /dev/sts3215/arm && echo "sts3215 arm path: root only (arbiterd opens it before dropping to uid 1000)"
echo "== arbiterd (sole controller of /dev/sts3215)"
arbiterd -c /etc/sleeper/workspace.conf -b sts3215:/dev/sts3215/arm -U 1000:1000 -v &
waitfor /dev/arbiter/admin 15
ls -l /dev/arbiter
echo "== links: policy (uid 1001) and UI (uid 1002)"
on -u 1001:1001 policy_link -d /dev/ser3 -v &
on -u 1002:1002 ui_link -d /dev/ser4 &
sleep 1
echo "== can the policy uid reach the servo bus or the admin path?"
on -u 1001:1001 sa_probe /dev/ser2 /dev/sts3215/arm /dev/arbiter/admin /dev/arbiter/propose
echo E2E_READY
# operator console: the host runner types jobctl commands here
PS1='operator$ ' ksh -i
