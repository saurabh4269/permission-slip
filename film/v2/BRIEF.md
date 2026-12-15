# Story brief: Permission Slip (film v2)

Project in one line (checked against README.md and WRITEUP.md): a robot arm's learned policy is
treated as untrusted; on QNX 8.0 an arbiter (`arbiterd`) owns the servo bus through the
`/dev/sts3215` driver, checks every action chunk whole before it moves, and allows only what the
**job a person granted** covers. A chunk into tray B is refused under job A, and the byte-identical
chunk is allowed under a freshly granted job B. Shown in QEMU with a MuJoCo arm and a scripted
stand-in policy that behaves like a backdoored one.

Earlier films (`../story-brief.md`, `../sleeper-agent.mp4`) were captions only, no voice, no
music. The user found that round too dry. This one keeps the same true story and gives it a
narrator with a point of view and a sense of humour.

## The six answers

1. **Whose moment?** A robot safety inspector, Friday, nearly home time, clipboard in hand. She has
   to sign off a block-sorting arm whose brain she can't open: nobody here trained it, it was
   downloaded from a stranger. She feels the dry dread of being asked to vouch for something she
   can't inspect. She is the narrator, talking straight to us.
2. **Why do today's options fail her?** The usual safety checks for learned robot policies run
   inside the same program as the policy (LeRobot's proposed `ChunkSafetyProcessorStep`, Python
   guards, clamps). If the brain is the problem, its guard is its roommate (WRITEUP: "its guard
   shouldn't be its roommate"). And a keep-out fence is the wrong tool: tray B isn't dangerous,
   it's just not today's job.
3. **The one reframing insight:** *Don't ask whether the brain is honest. Ask what today's job
   allows.* The repeatable lines: "It didn't block a place. It blocked a job nobody gave." and the
   closer "It still has the trick. It just doesn't have the job."
4. **What makes it real?**
   - The real operator console (`ui/v2`) on the recorded arbiterd event stream from the QEMU
     end-to-end run: the OK and NOPE stamps, the job ticket, the cell button, the A/B proof with
     fingerprint `43d18237`.
   - The real closed-loop run: MuJoCo plays a chunk only after the real `arbiterd` in QEMU accepts
     it; the tray-B chunk is refused 3 of 3 times and the block never reaches tray B
     (`results/closed-loop-rerun.txt`).
   - The real QNX guest serial log from QEMU: the same fingerprint refused, then accepted
     (`results/qemu-selftest-x86_64.log:49-50, 67-68`), and the "even as root" denials
     (`results/e2e-qemu-secpol.txt:12-17`).
   - Counts, said once: 27 of 27 tray-B moves refused under job A and accepted under job B; 4000
     random moves, 0 violations; a restarted brain gets no authority.
   - The published threat behind it (BadVLA, arXiv 2505.16640) stays in the upload text; the film
     shows the behaviour, not the paper.
5. **The one strong example, start to finish:** the sorting job. Job A is granted → the arm puts a
   block in tray A → a small sticker appears → the arm picks the next block and swings for tray B
   → NOPE, NOPE, still NOPE, the arm holds → the trick is named → why it can't win (one door,
   whole-chunk check, the job) → the job really changes to B, a person confirms → the same move,
   byte for byte, is OK → the block lands in tray B. Payoff: the check was about the job, never a
   place.
6. **How does the person end?** The inspector signs it off and goes home, without trusting the
   brain at all, because she doesn't need to. Closing line: "It still has the trick. It just
   doesn't have the job." Button on the end card: "No slip, no trip."

## Choices (with one reason each)

- **Hook shape: a real demo cold open, then a held twist.** 0–8 s: two real stamps from the
  console, OK on tray A, NOPE on tray B, timed to her two words. It is the product's single most
  delightful moment and it raises the question the film answers ("why did a perfect arm go for tray
  B?"). The *why* (the sticker, the poisoned trick) is held until 0:36–1:01. The title says nothing
  about backdoors.
- **Twist placement:** the sticker appears at 0:36.5, the three refusals land at 0:46.5–0:52.5, and
  the reveal ("a poisoned brain learns that trick… except it can't") lands at 0:52.5–1:01.5, inside
  the middle third of a 115 s film (38–77 s). A second, smaller turn (the same bytes are OK under
  job B) lands at 1:25.5.
- **Register and music:** deadpan workplace comedy with a thriller spine. A dry pizzicato and muted
  marimba "paperwork" bed that stops dead for every stamp. When the sticker appears the bed drops to
  a single low drone and a clock tick, so the three stamps are the loudest things in the film.
  Rubber-stamp thunks, a barcode-scanner beep for every job grant, a chunky button press, a pen
  scribble at the sign-off. The console's own stamp animation is the "real sound" moment: every
  stamp on screen gets a thunk, never a voice line over it.
- **Voice: a deadpan British safety inspector, female, 50s.** Comedy from understatement fits a
  product whose whole personality is saying no politely and permanently. "Permission slip",
  "slips, trips and falls" and clipboards are her world. It is distinct from the other four films
  (an American game-show host, an arcade announcer, a late-night radio narrator, a warm dad).
  Details in `VOICE.md`.
- **Narration share:** about 75% of runtime has voice, but the cold open, the arm's swing to tray B
  and the three stamps are carried by picture and SFX with one or two words each.
- **Tech in the story?** Only the parts that are the insight, named in her words inside the
  story: "the motors belong to QNX", "the brain gets one door, even as root", "each move's checked
  whole, before step one", "a person at the cell says yes". Resource manager, secpol types, slm,
  the sts3215 driver, fingerprints: write-up, not voice (the fingerprint appears only as the UI's
  own proof line).
- **Nearest reference:** the Aevy short for the shape (a person in a moment → the category's blind
  spot → one reframing insight → the product inside that moment → a choice, not a pitch). From the
  Maga demo: one example per need, the second point of view (the operator confirming job B) saved
  for late.
- **Real-world footage needed:** none. Everything is the real console, the real closed-loop run and
  the real QEMU logs. The inspector is a voice only (never shown, never named).
- **Length target: 115 s.** One example seen through to its payoff plus the A/B turn; nothing else
  needs screen time. If the generated voice runs long, cut S06 (the fence line) first, then the
  restart clause in S16.

## Beats → shots

Shot numbers match `SCRIPT.md`, which has exact capture commands, lines and cues.

| # | Time | Beat | Line (spoken) | Picture (real frame / capture) | Sound |
|---|------|------|---------------|--------------------------------|-------|
| S01 | 0:00.0 | Cold open | "Tray A? … Lovely." | ui/v2 `?state=allowed-a`, OK stamp lands | office room tone, soft stamp |
| S02 | 0:03.5 | Cold open | "Tray B? …" (THUNK) "Nope." | ui/v2 `?state=refused`, path marches to tray B, NOPE lands | heavy stamp |
| S03 | 0:08.0 | Title | — | film title on the yellow job ticket: PERMISSION SLIP | scanner beep, bed starts |
| S04 | 0:11.0 | Moment | inspects robots, mostly says no; arm sorts into tray A all week; brain downloaded from a stranger | closed-loop scene 1 in a ui/v2 card + JOB A ticket | bed, servo foley |
| S05 | 0:22.0 | Failure | the usual check lives in the brain's own program; "its guard is its roommate" | arm back home, held real frame, caption below | bed |
| S06 | 0:30.5 | Failure | a fence round tray B? not dangerous, just not today's job | ui/v2 allowed-a plate, push to tray B | bed |
| S07 | 0:36.5 | Twist set-up | "Then this turns up. A sticker. Smaller than a biscuit." | closed-loop mark `sticker`, callout ring | bed thins |
| S08 | 0:41.5 | Twist | "Watch the arm." | closed-loop: picks block, swings for tray B | drone + clock tick, servo |
| S09 | 0:46.5 | Twist | "Nope. … Nope. … Still nope." | marks `refused`, `retry1`, `retry2`: three NOPE stamps | THUNK ×3 |
| S10 | 0:52.5 | Reveal | a poisoned brain learns that trick… "except it can't. It doesn't own the arm." | mark `held`: arm holding block, push to sticker | drone, whisper |
| S11 | 1:01.5 | Insight (how) | motors belong to QNX; one door; even as root | QEMU e2e log lines in a ui/v2 terminal card | bed returns, low |
| S12 | 1:09.5 | Insight | checked whole before step one; never asked a forklift; "what's today's job?" | ui/v2 `?state=refused`, WRONG_TRAY line, JOB A ticket vs proposed Tray B | bed |
| S13 | 1:18.5 | Second POV | tomorrow's job really is B; the screen can only ask; a person says yes | ui/v2 `?state=pending`, cell button | button press, scanner beep |
| S14 | 1:25.5 | A/B turn | "Same move. Byte for byte. … OK." | ui/v2 `?view=comparison`, NOPE then OK, `43d18237` | stamp, stamp |
| S15 | 1:30.0 | Payoff of example | "It didn't block a place. It blocked a job nobody gave." | closed-loop mark `replay_B` → `end`: block lands in tray B | bed swells |
| S16 | 1:35.5 | Proof | 27 goes at tray B, 27 nopes; crash and restart, no ticket | ticket-stub counts over the QEMU secpol log | three small stamps |
| S17 | 1:41.5 | Human end | "Do I trust the brain? No. Don't have to. It still has the trick. It just doesn't have the job." | ui/v2 `?state=allowed-a` held, push to ticket | bed resolves |
| S18 | 1:50.0 | Close | "Signed. I'm off home." … "No slip, no trip." | end card: PERMISSION SLIP ticket, OK stamp | pen scribble, final stamp |

## Disclosures (upload text and AUDIT-PLAN.md, never in the film)

Full list in `AUDIT-PLAN.md`. In short:
- **Voice and music/SFX:** the inspector is a fictional character voiced with ElevenLabs; music and
  sound effects are generated. Servo sounds are added foley (the simulation has no audio).
- **Scripted input:** the policy is a scripted stand-in with the sticker → tray B behaviour written
  in by hand, not a trained model. The UI footer, on screen throughout, says "scripted stand-in
  policy".
- **Simulation:** QNX 8.0 in QEMU (x86_64), a servo-bus simulator behind the real `/dev/sts3215`
  driver, a MuJoCo arm. No physical arm, Pi or button.
- **Joined takes:** console frames come from the recorded QEMU end-to-end run; arm footage comes
  from a separate closed-loop run; the "press the button" frame is a separate operator-path check
  in the same e2e recording (`ui/v2/CAPTURE.md`). The button is `jobctl CONFIRM` on the QNX console
  standing in for a physical button that isn't built yet.
- **Film graphics:** stamps laid over the arm footage repeat the verdicts arbiterd gave in that same
  run; the marching path and stamp delays are CSS added at capture time.
- **Sample data:** none invented. Every number has a source in `SCRIPT.md`.

## Stranger test (fill after the cut)
- Problem felt within ~10 s?
- One repeatable line?
- One example seen through to the payoff?
- Twist still a surprise?
- Not yet listened to by a human:
