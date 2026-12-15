# QNX SDP 8.0: security policies (secpol), slm and abilities for sleeper-agent

Researched 2026-12-15 from the SDP 8.0 docs bundled in the local SDP (`/root/qnx800/target/qnx/usr/help/eclipse/plugins/`).
They match the online 8.0 pages (spot-checked secpol_language.html and slm.html with `webread`).
Tags: **[DOC]** a doc page says it. **[HDR]** from a header. **[TESTED]** checked with the local SDP
(`secpolcompile`, `qcc`, readelf, decoding a compiled blob). **UNVERIFIED** my inference, not yet run on a target.

Doc URLs read (base `https://www.qnx.com/developers/docs/8.0/`):
- `com.qnx.doc.security.system/topic/manual/secpol_language.html` (policy language)
- `.../manual/using_security_policies.html`, `setup_security_types.html`, `security_policies.html`,
  `developer_security_policies.html`, `integrator_security_policies.html`, `mkqnximage_secpol.html`,
  `abilities.html`, `process_manager_abilities.html`, `access_control.html`, `res_managers.html`,
  `restrict_permissions_by_object.html`, `check_custom_permissions.html`, `user_ids.html`, `troubleshooting.html`
- `com.qnx.doc.security.system/topic/secpol_resmgr_attach.html`, `secpol_transition_type.html`,
  `secpol_posix_spawnattr_settypeid.html`, `secpol_get_permission.html`, `secpol_check_permission.html`
- `com.qnx.doc.neutrino.utilities/topic/s/{secpolcompile,secpolpush,secpol,secpollaunch,secpolgenerate,slm,slmctl}.html`,
  `.../o/on.html`, `.../p/procnto.html`, `.../d/devc-ser8250.html`, `.../d/devc_options.html`
- `com.qnx.doc.neutrino.lib_ref/topic/p/procmgr_ability.html`, `.../r/resmgr_attach.html`

---

## 0. TL;DR for our design

1. Put `secpol.bin` in the IFS at `/proc/boot/secpol.bin`. Run `secpolpush` as the **first**
   command in the IFS startup script. Then start every long-lived process **with a type**
   (`on -T x_t ...`, or `<SLM:type>`). [DOC]
2. **Stopping policy_link from reaching the servo serial port works with secpol alone**, even
   though devc-ser8250 is a stock driver. A channel takes the type of the process that
   creates it, and a typed process can connect only to type-0 channels or to channel types
   its rules allow. So start the serial driver as `devc_ser_t` and give `policy_link_t` no
   `channel connect` rule for `devc_ser_t`. [DOC] **Caveat:** a server started *without* a
   type has type-0 channels, and anyone can connect to those. [DOC]
3. The stock `devc-ser8250` **and** `devc-serpl011` (the RPi driver) both call
   `secpol_resmgr_attach()` and `secpol_transition_type()` [TESTED: their dynamic symbol
   tables]. So a `mount_point` rule can set the owner, group and mode of `/dev/ser*` with no
   driver options and no `chmod`. This gives a second, POSIX layer of protection.
4. To deny spawn and fork to `policy_link_t`, declare **`default_rules`**. Without it, every
   type is silently given spawn and fork. `-spawn` inside an allow rule does **not** remove
   them. [TESTED: compiled blobs]
5. `resmgr_attach()` needs `PROCMGR_AID_PATHSPACE`, which is privileged (root-only by
   default). Once a policy is pushed, a path can be attached only if an `allow_attach` rule
   permits it. [DOC]

---

## 1. secpol policy language, compiling and booting

### Statements [DOC secpol_language.html]
Each statement ends with `;`. Comments start with `#`.

```
type screen_t;                       # type names: [A-Za-z_][A-Za-z0-9_]*, no hyphens
attribute secure;  type s1_t, secure; # attributes group types
allow server self:ability {          # grant procmgr abilities (root only by default)
    nonroot                          # ...also when euid != 0 (root AND non-root, never non-root only)
    mem_phys:0x1200000-0x24000000    # numeric subranges: a-b, a, a- ; comma lists
    setuid:4-6,23,96-
    settypeid:server1,server2        # settypeid/channel_connect take type NAMES
    channel_connect:server3
    able_create
    unlock                           # let the process change these abilities itself
    noinherit                        # don't pass these to children
};
ability network/bind/privport;       # declare a custom (dynamic) ability before use
allow mm_client mm_server:channel connect;     # client type -> channel type
allow { t1 t2 } { t3 t4 }:channel connect;     # sets expand to all combinations
allow_attach random_t /dev/random;              # who may resmgr_attach a path
allow_attach devb_t mount:/;                    # _FTYPE_MOUNT only; "mount+:" = both; no prefix = _FTYPE_ANY
allow_attach io_sock_t /dev/socket/* socket_t;  # 3rd field = type given to the CHANNEL
allow_attach unrestricted_t /…;                 # * wildcard, … (ellipsis; "..." works too) = any subpath
allow_link type1_t /usr/lib/ldqnx-64.so.2;      # pathmgr_symlink()/pathmgr_link()
default_spawn_type type1_t type2_t;             # force type change on spawn
derive_type type1 run type2;                    # used by secpol_transition_type(NULL,"run",0)
derive_type { type1 type2 } { run init } type3;
class file { read write delete execute };       # custom class
allow ptype ftype : file read;
gain_priv: file:read:file1_t                    # (inside an ability block) class:perm:type, * allowed
allow default_rules self:ability spawn;         # baseline for all types that have an allow rule
mount_point 1000:1001 rw-rw-r-- { /dev/random /dev/urandom };   # needs secpol_resmgr_attach()
mount_point 1000:1001 { rw-r--r-- u:99:rw g:100:rw } /dev/random; # ACL form
```
- `self` = the object type is the subject's own type. `default` is reserved (type id 0);
  don't give it to processes. [DOC]
- After a policy is pushed, **nothing can attach a path that no `allow_attach` rule
  permits** (procmgr symlinks included). [DOC]
- A channel takes the type of the process that created it. "By default, a process of any
  type is only allowed to connect to channels that have the type `default`." [DOC]
  The `secpolgenerate` doc adds that type 0 "allows all processes to connect to a channel,
  irrespective of the process's abilities". [DOC]
- `allow A B:channel connect` compiles to `CHANNEL_CONNECT allow root non-root ... subrange (B)`,
  so it applies to root and non-root processes alike. [DOC secpol.html sample output, TESTED in blob]
- **gain_priv rule** [DOC + TESTED]: if type X has `settypeid:Y`, and switching to Y would
  give a *non-root* process privileges X lacks, compilation fails unless X lists them with
  `gain_priv:`. Compiler output from our draft (before adding gain_priv):
  `error: type 'slm_t' cannot be granted ability 'settypeid:arbiterd_t' as it would gain abilities: pathspace: non-root channel_connect: non-root`.
  The fix was `gain_priv:pathspace,channel_connect,arbiter:*:arbiterd_t`. A `class` must
  be declared before `gain_priv` names it. `gain_priv:*` is rejected.

### Default abilities of a typed process [TESTED]
If a type has no `default_rules`, the compiler gives it 11 non-privileged abilities, granted
and **locked**, and denies everything else:
`spawn fork prot_exec pgrp map_fixed rconstraint public_channel runstate_burst prot_write_and_exec untrusted_exec sigev_thread`.
The secpol.html sample `user_1_t` shows the same list. Writing `allow t self:ability { -spawn -fork };`
compiles, but the blob **still grants SPAWN and FORK**. Declaring
`type default_rules; allow default_rules self:ability { ... };` **replaces** that set for
every type. I checked this by decoding the ability IDs in the compiled `.bin` against
`<sys/procmgr.h>`: 21=SPAWN, 22=FORK, 23=PROT_EXEC, 44=PUBLIC_CHANNEL, 58=CHANNEL_CONNECT.
`default_rules` can't be used with `secpolcompile -e`.

### How a process gets a type [DOC]
- IFS script: `on -T random_t -u 22:22 random`, or `on -T devc_pty_t devc-pty -U 37:37`.
  The `on` usage line is
  `on [-A ability-spec] ... [-T type] [-t tty] [-u uid[:gid[,gid,…]] | -u user_name] ...`
- slm: `<SLM:type>type_name</SLM:type>` (section 4).
- In code: `posix_spawnattr_settypeid()`, or `secpol_posix_spawnattr_settypeid(NULL, &attr, "name", flags)`
  (derived type; pass `SECPOL_TYPE_NAME` in flags to use a literal type name).
  Self-transition: `secpol_transition_type(NULL, NULL /*"run"*/, 0)`. Both need the
  `settypeid` ability for the target type.
- `secpollaunch` (setuid root) launches commands listed in
  `/proc/boot/secpollaunch-<callertype>.cfg` (`[cmd] cmd=... type=... creds=uid:gid`).
- Processes started from the IFS script **without** `on -T` appear as type 0 and only have
  the default abilities. "Anything that runs beyond startup should not" be untyped.
  Check with `pidin -f a_n` (the mkqnximage page writes it as `pidin -f an_`).
- There is **no** `procnto -S` for policies. `-S` sets the kernel-dump stack size. The
  policy is enforced from the moment `secpolpush` runs. [DOC procnto.html]
- `procnto -bl` (the default) makes `procmgr_ability()` calls that touch locked abilities
  **not fail**, so code that drops its own abilities keeps running when the policy has
  already locked them. [DOC]

### Compile, push, buildfile [DOC + TESTED]
```
# host (license-checked; local SDP works):
secpolcompile [-em] [-p policy-id] [-o output-file] file ...
secpolcompile -o secpol.bin policy.txt      # immutable (release)
secpolcompile -m -o secpol.bin policy.txt   # mutable: can be re-pushed (development)
secpolcompile policy.txt                     # no -o = syntax/consistency check only
```
- The default path is `SECPOL_DEFAULT_POLICY_FILE "/proc/boot/secpol.bin"` [HDR secpol.h].
  `secpolpush`, `secpol`, libsecpol and slm all read it. It **must** live there.
- Target: `secpolpush [-r range_file] [compiled_policy]`. It needs `PROCMGR_AID_MAC_POLICY`,
  which root in the IFS script has. Inspect with `secpol -v` (validate), `secpol -Q` (policy
  id; MSB set = immutable), `secpol -f connect -t devc_ser_t`, `secpol -f capability -t policy_link_t`.
- Buildfile (pattern from mkqnximage `opt_policy`, `opt_secpol`, `ifs.build`):
```
[+script] startup-script = {
    secpolpush                         # FIRST, before any typed process
    slogger2                           # (or: on -T slogger2_t -u 21:21 slogger2)
    waitfor /dev/slog
    on -T devc_ser_t devc-ser8250 -e -b115200 2f8,3     # x86 QEMU COM2; Pi5: devc-serpl011 ...
    waitfor /dev/ser2
    on -T slm_t slm -Vvv /proc/boot/slm.cfg &           # mkqnximage uses exactly this form
}
secpol.bin=build/secpol.bin            # -> /proc/boot/secpol.bin
bin/secpol
bin/secpolpush
[perms=ugo=rx,u+s] bin/secpollaunch    # only if used
lib/libsecpol.so.1                     # needed by slm, devc-ser8250, devc-serpl011, our apps
[perms=0444] slm.cfg=build/slm.cfg
usr/sbin/slm
bin/slmctl
usr/lib/libexpat.so.2                  # slm deps: libexpat.so.2 libsecpol.so.1 libqh.so.1 (readelf, TESTED)
lib/libqh.so.1                         # UNVERIFIED exact target path of libqh
```
- mkqnximage can generate a policy with `--secpol=open --policy=...`. In that mode
  `secpolgenerate` runs and writes the observed rules to `/dev/secpolgenerate/policy`
  (plus `errors` and `unused`). This is the recommended way to find the rules for system
  services such as slogger2, io-sock and devb. [DOC mkqnximage_secpol.html]

---

## 2. Labelling a resource manager's channel and path

There is **no** `secpol_open_name()`. The libsecpol API in SDP 8.0 [HDR secpol/secpol.h],
link with **`-lsecpol`** (`libsecpol.so.1`):
```c
#include <secpol/secpol.h>
secpol_file_t *secpol_open(const char *path, uint32_t flags);   /* flags: SECPOL_USE_AS_DEFAULT */
void      secpol_close(secpol_file_t *handle);
uint32_t  secpol_get_type_id(secpol_file_t *h, const char *type_name);   /* SECPOL_INVALID_TYPE on miss */
const char *secpol_get_type_name(secpol_file_t *h, uint32_t type_id);
uint32_t  secpol_type_id(void);                                          /* caller's own type */
int       secpol_transition_type(secpol_file_t *h, const char *name, uint32_t flags);
int       secpol_posix_spawnattr_settypeid(secpol_file_t *h, posix_spawnattr_t *attrp,
                                           const char *name, uint32_t flags);
secpol_permission_t *secpol_get_permission(secpol_file_t *h, const char *cls,
                                           const char *perm, unsigned flags); /* SECPOL_PERM_STRICT */
int       secpol_check_permission(const struct _msg_info *info, uint32_t otype,
                                  const secpol_permission_t *perm);  /* 0 = allowed, -1/EPERM */
int       secpol_get_policy_id(uint32_t *policy_id);
int       secpol_resmgr_attach(secpol_file_t *h, struct _dispatch *dpp, struct _resmgr_attr *attr,
                               const char *path, enum _file_type file_type, unsigned flags,
                               const struct _resmgr_connect_funcs *connect_funcs,
                               const struct _resmgr_io_funcs *io_funcs,
                               struct _iofunc_attr *iofunc_attr, bool *perms_set);
```
I compiled a test file using these calls (plus `procmgr_ability`) for x86_64, and built
and linked it for aarch64le with `-lsecpol`. [TESTED]

How the labelling works [DOC]:
- **The channel type is the creator's type**, unless the matching `allow_attach` rule has a
  3rd field, which changes the channel's type when that path is attached:
  `allow_attach arbiterd_t /dev/arbiter/admin arbiter_admin_t;`. The doc says this lets a
  process with *multiple channels* give each one different rules. **So arbiterd needs two
  channels (two `dispatch_create()` calls) if propose and admin are to have different
  channel types.** UNVERIFIED: what happens when one channel is attached to two paths whose
  rules name different channel types.
- Clients get access through `allow client_t arbiter_propose_t:channel connect;`.
- `secpol_resmgr_attach()` works like `resmgr_attach()` and also applies `mount_point`
  owner, group, mode and ACLs from the policy. With no policy file it behaves exactly like
  `resmgr_attach()`. It returns ENOTSUP if the policy has ACLs and
  `mount->conf` lacks `IOFUNC_PC_ACL`.
- Simpler alternative (one channel): attach both paths to one channel typed `arbiterd_t`.
  In the admin `io_open` handler, call
  `secpol_check_permission(&ctp->info, secpol_type_id(), s_admin_perm)` and return `EPERM`
  if it fails. Rules: `class arbiter { propose admin }; allow jobctl_t arbiterd_t:arbiter { propose admin };`.
  With no policy loaded, this check falls back to env vars `SECPOL_<class>_<perm>_GID`,
  `SECPOL_<class>_GID`, `SECPOL_GID`, and otherwise requires root. [DOC check_custom_permissions.html]

---

## 3. Denying /dev/ser* to an untrusted process

**Answer: yes, a policy can deny it without changing the driver.** There are three layers,
from strongest to weakest:

1. **Channel connect (secpol, mandatory).** Start the driver typed: `on -T devc_ser_t devc-ser8250 ...`
   (or as an slm component with `<SLM:type>devc_ser_t</SLM:type>`). Its channel is then
   `devc_ser_t`. `policy_link_t` has no `allow policy_link_t devc_ser_t:channel connect;`
   and no `channel_connect:devc_ser_t` ability, so its `open("/dev/ser2")` fails at
   connect time. The `channel_connect` ability covers "channels belonging to other
   processes and that have a type ID other than 0". [DOC abilities.html,
   secpol_language.html] UNVERIFIED: the exact errno (probably EACCES or EPERM); check on
   target. **The driver must not be started untyped**, because type-0 channels are open to
   everyone. The same rule covers `/dev/sts3215` if that name is a symlink to `/dev/serN`
   (UNVERIFIED: whether creating the symlink needs `allow_link`). If `/dev/sts3215` is
   instead a path that arbiterd attaches, use `allow_attach` and don't grant connect.
2. **POSIX permissions via `mount_point`.** devc-ser8250 and devc-serpl011 import
   `secpol_resmgr_attach`, `secpol_transition_type`, `secpol_open` and `secpol_close`
   [TESTED: readelf dyn-syms]. So `mount_point 0:1000 rw-rw---- /dev/ser*;` makes
   `/dev/serN` root-owned, group 1000, mode 0660 when the driver attaches. Run policy_link
   as uid/gid 1001, outside group 1000. The documented devc-ser options have **no**
   `-U` or permission flag (`devc_options.html` lists `-u unit` = unit number only). The
   other way is `chmod 600 /dev/ser2` / `setfacl` after the driver starts (from the IFS
   script, or an slm `launch="builtin"` `chmod` component). UNVERIFIED: whether io-char
   allows chmod on its device paths, and the default mode of `/dev/serN`.
   Caveat: devc-ser* calls `secpol_transition_type()` after init. With no `derive_type devc_ser_t run ...`
   rule the call fails, which is harmless, and the driver keeps `devc_ser_t`. If you add a
   derived type, it needs `io` and `interrupt` too (UNVERIFIED), so leave it out.
3. **Abilities.** Run policy_link non-root, and give it no `setuid`, `setgid`,
   `spawn_setuid`, `settypeid`, `pathspace`, `spawn`, `fork`, `io`, `mem_phys` or
   `interrupt`. Without `mem_phys` and `io` it can't drive the UART registers directly
   either.

Without secpol, only layers 2 and 3 apply. The security docs warn that resmgr channels are
"exposed to all processes ... (unless security policies are used)" and that /dev directory
permissions don't protect them. [DOC res_managers.html] So **secpol channel-connect is the
cleanest control**, and POSIX permissions are defence in depth.

---

## 4. slm configuration [DOC slm.html, slmctl.html]

```
slm [-avV] [-b seconds] [-D debug_mode] [-n subsystem_path] [-p priority] [-P search_path]
    [-r recovery_mode] [-R frequency/sec|min|hour] [-s comp_name] [-t polling_interval]
    [-T total_wait] [-x comp_name] config_file
```
- slogger2 must already be running. Defaults: `-r restart` (none|stop|restart), and
  `-R 2/min` (the maximum number of recovery attempts in that period). `-b N` adds an
  N-second back-off per retry. Control path is `/dev/slm`.
- Started from the IFS: `on -T slm_t slm -Vvv /proc/boot/slm.cfg &` (mkqnximage snippet
  `ifs_start.~30.builtin`).
- `slmctl "restart arbiterd"`, `slmctl "listall"`, `slmctl "stop policy_link"`. "Only the
  system superuser (UID 0) can execute the commands." (slm also imports
  `secpol_check_permission`, so policy-based permissions for these commands may exist.
  UNVERIFIED which class and permission names.)
- **Restart semantics:** any termination is *abnormal*, and gets restarted, unless slm
  stopped the process itself (slmctl stop, or a dependency) or the component uses
  `wait="exits"` and exited with the expected code. Restarts stop if the process dies too
  often (`-R`).

Element syntax (only `<SLM:command>` is mandatory):
```xml
<SLM:component name="component_name">
  <SLM:command launch="critical|pathname|session|builtin">/proc/boot/arbiterd</SLM:command>
  <SLM:args>-v --foo "a b"</SLM:args>
  <SLM:depend state="session|stateless">other_component</SLM:depend>
  <SLM:waitfor wait="none|delay|pathname|exits|blocks" polltime="100:20000">/dev/arbiter/propose</SLM:waitfor>
  <SLM:repair backoff="2">restart</SLM:repair>      <!-- default|none|stop|restart -->
  <SLM:user>1000:1000</SLM:user>                     <!-- uid | :gid | uid:gid, names allowed -->
  <SLM:groups>1003,1004</SLM:groups>
  <SLM:type>arbiterd_t</SLM:type>                    <!-- secpol type to launch as -->
  <SLM:ability>...</SLM:ability>                     <!-- same syntax as on -A; types preferred -->
  <SLM:priority>20r</SLM:priority>  <SLM:runmask>0x3</SLM:runmask>
  <SLM:envvar clear="none|login|all">VAR=value</SLM:envvar>
  <SLM:stdout iomode="a">/tmp/x.log</SLM:stdout>  <SLM:stderr>...</SLM:stderr>
  <SLM:stop stop="signal" child="true" timeout="2000">TERM</SLM:stop>
  <SLM:rlimit>resource:soft:hard</SLM:rlimit>  <SLM:cd>/tmp</SLM:cd>
</SLM:component>
<SLM:module name="robot"><SLM:member>arbiterd</SLM:member></SLM:module>
```
Root element: `<SLM:system> ... </SLM:system>`. Builtins: `<SLM:command launch="builtin">chmod</SLM:command><SLM:args>/dev/ser2 0600</SLM:args>`
(chmod, mkdir, link, symlink, pathmgr_symlink, pathmgr_unlink, remove, unlink, system, no_op).
mkqnximage's own slm.cfg (snippets/slm.builtin) uses `<SLM:waitfor wait="exit" />` for
one-shot scripts, while the slm doc spells it `exits`. UNVERIFIED which one slm accepts; use `exits`.

**slm and secpol:** slm reads the policy, maps `<SLM:type>` to an id with
`secpol_get_type_id`, and spawns with `posix_spawnattr_settypeid` [TESTED: slm imports].
If no policy is loaded it logs "No security policy configured, type IDs will be ignored"
[TESTED: string in the binary]. So `slm_t` needs `settypeid:<each child type>`, plus
`spawn_setuid` and `spawn_setgid` for each `<SLM:user>`, plus `gain_priv` (section 1).
mkqnximage runs slm itself typed `slm_t`.

Sketch for our processes (UNVERIFIED as a whole; element syntax per doc):
```xml
<SLM:system>
  <SLM:component name="arbiterd">
    <SLM:command>/proc/boot/arbiterd</SLM:command>
    <SLM:user>1000:1000</SLM:user> <SLM:type>arbiterd_t</SLM:type>
    <SLM:waitfor wait="pathname">/dev/arbiter/propose</SLM:waitfor>
    <SLM:repair backoff="1">restart</SLM:repair>
  </SLM:component>
  <SLM:component name="policy_link">
    <SLM:depend state="stateless">arbiterd</SLM:depend>
    <SLM:command>/proc/boot/policy_link</SLM:command>
    <SLM:user>1001:1001</SLM:user> <SLM:type>policy_link_t</SLM:type>
    <SLM:repair backoff="1">restart</SLM:repair>
  </SLM:component>
  <SLM:component name="ui_link"> ... <SLM:user>1002:1002</SLM:user> <SLM:type>ui_link_t</SLM:type> </SLM:component>
  <SLM:component name="jobctl">  ... <SLM:user>1003:1003</SLM:user> <SLM:type>jobctl_t</SLM:type> </SLM:component>
</SLM:system>
```

---

## 5. procmgr abilities [DOC abilities.html, procmgr_ability.html; HDR sys/procmgr.h]

```c
#include <sys/procmgr.h>   /* libc */
int procmgr_ability(pid_t pid /*0=self*/, unsigned ability, ... /* [uint64_t lo, uint64_t hi] */);
/* each arg = PROCMGR_AID_x | PROCMGR_AOP_{DENY,ALLOW,SUBRANGE,LOCK,INHERIT_YES,INHERIT_NO}
 *            | PROCMGR_ADN_{ROOT,NONROOT};  terminate with PROCMGR_AID_EOL (may carry ops = "all others") */
procmgr_ability(0,
    PROCMGR_ADN_ROOT|PROCMGR_ADN_NONROOT|PROCMGR_AOP_DENY|PROCMGR_AOP_LOCK|PROCMGR_AID_SPAWN,
    PROCMGR_ADN_ROOT|PROCMGR_ADN_NONROOT|PROCMGR_AOP_DENY|PROCMGR_AOP_LOCK|PROCMGR_AID_FORK,
    PROCMGR_ADN_ROOT|PROCMGR_ADN_NONROOT|PROCMGR_AOP_DENY|PROCMGR_AOP_LOCK|PROCMGR_AID_SETUID,
    PROCMGR_ADN_ROOT|PROCMGR_ADN_NONROOT|PROCMGR_AOP_DENY|PROCMGR_AOP_LOCK|PROCMGR_AID_PATHSPACE,
    PROCMGR_AID_EOL);                                         /* compiles, TESTED */
/* doc example: drop everything as root and lock */
procmgr_ability(0, PROCMGR_ADN_ROOT|PROCMGR_AOP_DENY|PROCMGR_AOP_LOCK|PROCMGR_AID_EOL);
```
Granting a privileged ability needs `able_priv`. Changing another process's abilities
needs `xprocess_able`. Inheritance is off by default, but `fork()` copies everything.
With a policy, prefer policy rules: locked abilities ignore these calls under `-bl`.

| policy name | constant (value) | privileged | controls |
|---|---|---|---|
| spawn | PROCMGR_AID_SPAWN (21) | No | exec*(), spawn*(), posix_spawn() |
| fork | PROCMGR_AID_FORK (22) | No | fork() |
| setuid / setgid | PROCMGR_AID_SETUID (2) / SETGID (3) | Yes | set uid/gid to other values; subrange = ids |
| spawn_setuid / spawn_setgid | PROCMGR_AID_SPAWN_SETUID (0) / SPAWN_SETGID (1) | Yes | uid/gid of posix_spawn child |
| settypeid | PROCMGR_AID_SETTYPEID (60) | Yes | type id on spawn / secpol_transition_type; subrange = type names |
| channel_connect | PROCMGR_AID_CHANNEL_CONNECT (58) | Yes | connect to other processes' channels with type id != 0 |
| pathspace | PROCMGR_AID_PATHSPACE (5) | Yes | resmgr_attach(), pathmgr_symlink() |
| path_trust | PROCMGR_AID_PATH_TRUST (40) | Yes | mark a filesystem as trusted (pathtrust) |
| untrusted_exec | PROCMGR_AID_UNTRUSTED_EXEC (67) | No | exec from untrusted filesystems |
| public_channel | PROCMGR_AID_PUBLIC_CHANNEL (44) | No | ChannelCreate without _NTO_CHF_PRIVATE; dispatch_create(), name_attach() |
| io | PROCMGR_AID_IO (31) | Yes | ThreadCtl(_NTO_TCTL_IO / _IO_LEVEL / _IO_PRIV); subrange 0 or 1 |
| interrupt | PROCMGR_AID_INTERRUPT (29) | Yes | InterruptAttachEvent()/InterruptAttachThread(); subrange = irq |
| mem_phys | PROCMGR_AID_MEM_PHYS (16) | Yes | mmap physical memory, mmap_device_io/memory |
| mac_policy | PROCMGR_AID_MAC_POLICY (59) | Yes | secpolpush |
| able_priv / xprocess_able | 61 / 62 | Yes | enable privileged abilities / change another process |

Custom iofunc abilities to keep away from untrusted code: `iofunc/read`, `iofunc/exec`,
`iofunc/dup`, `iofunc/chown`. The `on -A` syntax is comma-separated, e.g.
`on -A nonroot,allow,pathspace -A nonroot,deny,spawn ...`. UNVERIFIED in that exact form;
the documented example is `on -A root,deny,fork -A nonroot,allow,confset:2`.

---

## 6. resmgr_attach and non-root [DOC resmgr_attach.html, abilities.html, secpol.html]

- `resmgr_attach()`: "Your process needs ... `PROCMGR_AID_PATHSPACE`, to add a name to
  the pathname space." `pathspace` is privileged (`ABLE_ALLOW_ROOT` only in
  `<sys/procmgr.h>`). A non-root process can attach paths only if it was granted
  pathspace for the **nonroot** domain: either with `procmgr_ability(...ADN_NONROOT|AOP_ALLOW|AID_PATHSPACE...)`
  while still root and then `setuid()`, or with a policy (`allow arbiterd_t self:ability { nonroot pathspace };`).
  It also needs `public_channel` (non-privileged, in the defaults) to create the channel.
- With no policy, any process holding pathspace can attach anywhere. With a policy, it
  can attach only where `allow_attach` permits. `allow_attach` also gives the type
  pathspace: secpol.html shows "gained it as a result of allow_attach rules". In my test,
  a type with an `allow_attach` rule and no `nonroot` got pathspace for root only, so add
  `nonroot pathspace` explicitly. [TESTED: gain_priv warnings]

---

## 7. Draft policy (compiles with SDP 8.0 `secpolcompile -o secpol.bin`, rc=0) [TESTED compile; runtime UNVERIFIED]
I decoded the compiled blob: `policy_link_t`, `ui_link_t` and `jobctl_t` get **no SPAWN or
FORK**, plus CHANNEL_CONNECT limited to their allowed types. `slm_t` gets
spawn/fork/settypeid/spawn_setuid 1000-1010. The `mount_point` rules encode
1000:1003 0660, 1000:1000 0666 and 0:1000 0660. Expect to add rules for system services
(slogger2, devc-con, pipe, etc.). Booting once with `mkqnximage --secpol=open`, or running
`secpolgenerate`, will list what is missing.

```
# sleeper-agent draft security policy (compiles with SDP 8.0 secpolcompile)
type slm_t;
type slogger2_t;
type devc_ser_t;
type arbiterd_t;
type arbiter_propose_t;   # channel type for /dev/arbiter/propose
type arbiter_admin_t;     # channel type for /dev/arbiter/admin
type policy_link_t;
type ui_link_t;
type jobctl_t;

# custom permission class checked inside arbiterd (secpol_check_permission)
class arbiter { propose admin };

# Baseline non-privileged abilities for EVERY type. Declaring default_rules
# replaces the built-in default set (spawn fork prot_exec pgrp map_fixed
# rconstraint public_channel runstate_burst prot_write_and_exec
# untrusted_exec sigev_thread). Here spawn and fork are left out.
type default_rules;
allow default_rules self:ability {
    nonroot
    prot_exec map_fixed pgrp rconstraint public_channel
    runstate_burst sigev_thread
};

# slm: launches everything with a type and uid/gid
allow slm_t self:ability {
    nonroot
    spawn fork
    settypeid:slogger2_t,devc_ser_t,arbiterd_t,policy_link_t,ui_link_t,jobctl_t
    spawn_setuid:1000-1010
    spawn_setgid:1000-1010
    gain_priv:pathspace,channel_connect,arbiter:*:arbiterd_t
};
allow slm_t slogger2_t:channel connect;

# serial driver. No derive_type rule, so its secpol_transition_type() call fails
# harmlessly and it keeps devc_ser_t (see section 3).
allow devc_ser_t self:ability { io interrupt mem_phys };
allow_attach devc_ser_t /dev/ser*;
mount_point 0:1000 rw-rw---- /dev/ser*;     # owner root, group 1000 (arbiterd)

# arbiter: two channels, one per path, each with its own channel type
allow arbiterd_t self:ability { nonroot pathspace };   # attach paths while uid 1000
allow_attach arbiterd_t /dev/arbiter/propose arbiter_propose_t;
allow_attach arbiterd_t /dev/arbiter/admin   arbiter_admin_t;
allow arbiterd_t { devc_ser_t slogger2_t }:channel connect;
mount_point 1000:1000 rw-rw-rw- /dev/arbiter/propose;
mount_point 1000:1003 rw-rw---- /dev/arbiter/admin;

allow policy_link_t arbiter_propose_t:channel connect;
allow policy_link_t arbiterd_t:arbiter propose;
allow ui_link_t     arbiter_propose_t:channel connect;
allow ui_link_t     arbiterd_t:arbiter propose;
allow jobctl_t { arbiter_propose_t arbiter_admin_t }:channel connect;
allow jobctl_t arbiterd_t:arbiter { propose admin };
allow { policy_link_t ui_link_t jobctl_t } slogger2_t:channel connect;
```

Things to verify on QEMU first (all UNVERIFIED):
- `open("/dev/ser2")` from `policy_link_t` fails, and with which errno.
- `pidin -f a_n` shows every process typed.
- `ls -l /dev/ser*` and `/dev/arbiter/*` show the `mount_point` owners and modes.
- Whether processes need connect rules for the procnto-served paths (`/dev/null`,
  `/dev/shmem`) or for slogger2. Those are probably type 0 if slogger2 starts untyped.
- `slmctl "listall"` works, and slm restarts a `kill -9`'d policy_link.

Local SDP facts: headers `/root/qnx800/target/qnx/usr/include/secpol/{secpol.h,secpolev.h,ids.h}`;
libs `target/qnx/{x86_64,aarch64le}/lib/libsecpol.so.1` (plus `libsecpol-gen.so.1`, `libsecpolev.so.1`);
target tools `bin/{secpol,secpolpush,secpollaunch,secpolgenerate,secpolmonitor}`, `usr/sbin/slm`, `bin/slmctl`;
host tool `host/linux/x86_64/usr/bin/secpolcompile`. There are no `*.pol` sample files. The
working examples are the mkqnximage inputs under `/root/qnx800/host/common/mkqnximage/`
(`snippets/slm.builtin`, `snippets/secpolused.builtin`, `opt_scripts/opt_secpol`, `opt_scripts/opt_policy`).
The Pi 5 serial driver is `aarch64le/sbin/devc-serpl011`.
