# Voice: Permission Slip (film v2)

## The character: the Inspector

A robot-safety inspector in her fifties. Thirty years of forklifts, lifts, fire doors and one
bouncy castle she still won't talk about. She has said "no" more often than anyone alive and has
never once raised her voice to do it. It's Friday, nearly home time, and someone wants her to sign
off a robot arm whose brain was downloaded from a stranger. She can't open the brain, so she
watches what it does. Her comedy is understatement: "Lovely." means the opposite; "Still nope." is
as angry as she gets. She respects the product the way she'd respect a good fire door: quietly,
completely, without fuss. At the end she signs and goes home. She is never seen and never named.

Why her: the product's whole personality is a polite, permanent no on a rubber stamp. A deadpan
inspector turns every NOPE into a punchline without making the safety story silly. She is the only
British, dry, low-energy voice in the five films (the others: an American game-show host, a
gravelly arcade announcer, a calm late-night radio narrator, a warm dad), so the set stays distinct.

## Requirements

| | |
|---|---|
| Gender / age | female, 50s (sounds 50–60; not elderly, not young) |
| Accent | British. Southern English / light RP ("Home Counties council officer") is the target; a dry Yorkshire or Lancashire voice is an equally good second choice. Not posh-theatrical, not a cartoon. |
| Timbre | mid-low, a little gravel, close-mic'd, dry (no reverb). |
| Energy | low and steady, 3/10. Never rises for excitement; rises a hair for the questions ("Tray B?"). |
| Pace | slow-deliberate: ~145–155 words/min in the long lines, with real pauses at "…". Punchlines land *after* a pause, flat. |
| Must do well | a believable throat-clear and sigh; a whisper that stays intelligible (S10); a short, private laugh (S17) that sounds like a person, not a sitcom; the same "Nope" three times with rising, tiny irritation. |
| Must avoid | announcer cadence, smiley "explainer" upspeak, American vowels, breathy ASMR, theatrical villainy. |

## ElevenLabs v3 settings (starting point)

- Model `eleven_v3`, output 44.1 kHz.
- **Stability: "Natural" (≈0.5).** "Robust" flattens the tags (the sigh and laugh vanish);
  "Creative" over-acts the jokes. If a take turns chirpy, go one notch toward Robust for that line only.
- Speed 0.95–1.0. Never speed takes up past 1.05× in the edit.
- Similarity/clarity high enough that the S02, S09 and S14 single words sound like the same woman
  (generate those three shots with identical settings and the same seed if the API allows).
- One line per request (per shot), so pauses and tags stay where they are written; the cache key is
  the exact text + settings (VIDEO-PLAN pipeline).
- Tags used, sparingly (6 in the whole film): `[clears throat]` (S04), `[sighs]` (S04), `[flatly]`
  (S09), `[whispers]` (S10), `[short laugh]` (S17), plus the written "uh…" in S05. Don't add more.
- Check every take by transcribing it back: the transcript must match `SCRIPT.md`'s voice block
  word for word (tags excluded), and "QNX" must be heard as "Q-N-X".

## Three test lines (audition every candidate on these)

1. `Tray A? … Lovely.` then `Tray B? … Nope.` (understatement, and the stamp gap)
2. `[clears throat] I inspect robots. Mostly, I say no. … Who trained its brain? [sighs] Nobody. Downloaded it. From a stranger.`
3. `A poisoned brain can learn that trick. See the sticker, wrong tray. … [whispers] Except it can't. It doesn't own the arm.`

Pick the voice that makes line 1 funny with no music under it.

## Candidates

`shared/video/voice/samples/` did not exist when this was written (2026-12-15; `shared/video/voice/`
had no files yet), so no candidates are named. Requirements only.

When the samples exist, shortlist 2–3 voices that pass all three test lines. Search the
ElevenLabs library for: *British, middle-aged, female, narration, dry / deadpan / matter-of-fact /
documentary*, and for a northern alternative *Yorkshire, female, mature, conversational*. Reject any
voice that can't do the S10 whisper without losing words.
