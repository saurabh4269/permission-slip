# Upload text: Permission Slip

Film: `film/v2/permission-slip.mp4` (1920×1080, 30 fps, about 1:53).
Thumbnails: `shared/branding/permission-slip/thumb-16x9.png` (YouTube, 1280×720) and
`shared/branding/permission-slip/thumb-3x2.png` (Devpost, 1500×1000). Neither has any text.

## YouTube

**Title** (60 characters or fewer):
> Permission Slip: the robot arm that can't do a job nobody gave it

**Description:**

> A robot arm's brain was downloaded from a stranger. Nobody can open it. So we stopped asking whether the brain is honest, and started asking what today's job allows.
>
> Permission Slip runs on QNX 8.0. An arbiter owns the servo bus, checks every action chunk whole before the arm moves, and allows only what the job a person granted covers. A move into tray B is refused under job A. The byte-identical move is accepted once a person grants job B.
>
> What you're seeing:
> - The operator console (ui/v2), driven by the event stream recorded from the QEMU end-to-end run.
> - A real closed-loop run: a MuJoCo SO-101 arm plays a chunk only after arbiterd, running in QNX 8.0 under QEMU, accepts it. Under job A, the tray-B chunk was refused 3 of 3 times, and the block never reached tray B. Under job B, the same chunk was accepted.
> - Log lines copied verbatim from the committed QEMU runs.
>
> Honest notes:
> - Everything runs in simulation: QNX 8.0 on x86_64 under QEMU, a servo-bus simulator behind the real /dev/sts3215 driver, and a MuJoCo arm. There's no physical arm, Raspberry Pi or button yet.
> - The "brain" is a scripted stand-in policy. Its sticker-to-tray-B behaviour is written by hand; it imitates a backdoored policy and isn't a trained or poisoned model. The threat it imitates is published (BadVLA, arXiv 2505.16640).
> - "A person at the cell says yes" is `jobctl CONFIRM` on the QNX console, which is what the physical button will send. The lilac button in the console is an illustration.
> - The film joins three takes into one story: console frames from the recorded e2e run, the "press the button" frame from a separate operator-path check later in that same recording, and arm footage from a separate closed-loop run. The stamps over the arm footage repeat the verdicts the same run gave at those frames. Some frames are held (paused) for narration; nothing is sped up.
> - The narrator is a fictional character, and her voice is synthesized (ElevenLabs). The music and sound effects are generated too. The simulation has no audio of its own.
>
> Numbers in the film come from committed results files: 27 of 27 tray-B moves refused under job A and accepted under job B; 4000 random chunks with 0 violations; 169/169 core tests and 30/30 QNX selftest checks.
>
> Code: https://github.com/saurabh4269/permission-slip

**Tags:** QNX, robotics, robot safety, embedded systems, MuJoCo, SO-101, LeRobot, robot learning, backdoor, AI safety, real-time OS, hackathon

## Devpost

- **Project name:** Permission Slip
- **Tagline (≤ 200 characters):** A robot arm that only does the job a person granted. Its brain can be backdoored, and it still can't move into the wrong tray, because QNX owns the motors and checks the job.
- **Video:** the YouTube link to this film.
- **Thumbnail / gallery image:** `shared/branding/permission-slip/thumb-3x2.png`
- **Built with:** QNX 8.0, C, QEMU, MuJoCo, Python, LeRobot SO-101 model, HTML/CSS/JS
- **Try it out:** https://github.com/saurabh4269/permission-slip
- **Short "what it does":** The policy that drives the arm is treated as untrusted. On QNX 8.0, an arbiter owns the servo bus through the /dev/sts3215 driver. The policy gets one door, `/dev/arbiter/propose`, and can't open anything else, even as root. Each action chunk is checked whole before step one, against the job a person granted. Under job A, the chunk into tray B is refused; once a person grants job B, the same bytes are accepted. A crashed and restarted policy gets no authority.
- **Disclosure line (in "Challenges" or "What's next"):** Shown in QEMU with a simulated arm, bus and button, and a scripted stand-in policy. The narration voice is synthesized.
