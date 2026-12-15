# Look: Permission Slip (film v2)

The film should look like the console kept running and started telling a story. Every title,
lower-third, caption, transition and the end card is made from the ui/v2 "stamp and ticket" design
(`ui/v2/DESIGN.md`): warm paper, hard ink rules, flat offset shadows, a yellow job ticket, pink
NOPE and mint OK rubber stamps. No gradients, no glows, no blur, no generic slide templates.

Paths below are relative to `projects/sleeper-agent/`.

## Tokens (copy exactly; `ui/v2/style.css:4`)

```css
:root{
  --ink:#191a16;      /* all text, rules, shadows */
  --paper:#fff8e9;    /* page background */
  --white:#fffdf5;    /* cards, mast, footer, caption strips */
  --yellow:#ffdc42;   /* job ticket, pair-card heads, PENDING */
  --pink:#ff93b7;     /* NOPE stamp, refusals, "cannot" underlines */
  --mint:#8ee4b1;     /* OK stamp, brand mark, "only door" highlight */
  --lilac:#d0b8f7;    /* cell-button plate */
  --rule:3px solid var(--ink);
  --shadow:6px 6px 0 var(--ink);
  --mono:Plex,ui-monospace,monospace;
  --display:Archivo,Impact,sans-serif;
}
```

Extra colours already used by the console, for film overlays on the arm footage:
- refused path / callouts on footage: `#9f1f51`; allowed path: `#1f4436` (`ui/v2/app.js:75`)
- tray-label text `#30352d`, leader lines `#565b4e`, Plex 29 px, letter-spacing .65
  (`ui/v2/app.js:91-92`)
- camera-card background `#edead7` (`style.css:37`); focus purple `#6d33a2` (`style.css:6`, use
  nowhere in the film)

At 1920×1080 the console's `clamp()` values resolve to their middle terms; use these fixed sizes in
Remotion: rule 3 px, card shadow 6 px, ticket shadow 6 px (`filter:drop-shadow`), button shadow 3 px.

## Type (vendored, SIL OFL; licences next to the files)

| Role | Family | File | Where the console uses it |
|---|---|---|---|
| Display: headlines, stamps, ticket job name, title, end card | Archivo Black 400 | `ui/v2/assets/fonts/archivo-black.woff2` | `style.css:1,19,40,55,62`; letter-spacing −.065 to −.075 em, line-height .95–.99 |
| Body: captions, lower-third values, tagline | Instrument Sans 400–700 | `ui/v2/assets/fonts/instrument-sans.woff2` | `style.css:2,4,20`; captions at 500, −.02 em |
| Mono: labels, technical lines, terminal card, chips | IBM Plex Mono 400 | `ui/v2/assets/fonts/ibm-plex-mono.woff2` | `style.css:3,21,47`; labels UPPERCASE, +.07 to +.11 em |

Import them in Remotion with the same `@font-face` rules as `style.css:1-3` (family names `Archivo`,
`Instrument`, `Plex`), pointing at those files. Don't substitute Google-hosted versions.

## Icons
Lucide 0.468.0 glyphs, inlined by `ui/v2/assets/icons/sprite.js` (licence
`ui/v2/assets/icons/LICENSE.txt`): `fingerprint` (brand, proof line), `route` (move card,
proposed), `lock-keyhole` (ticket), `check` / `x` (inside stamps), `hand` (cell button),
`circle-pause` (pending), `square-terminal` (technical line, terminal card), `radio` (source chip).
Stroke 2–2.65, round caps (`style.css:7`). Use only these.

## Components to reuse (as Remotion components, re-built from the CSS)

| Component | Source | Film use |
|---|---|---|
| Mast: brand mark (mint square, rotated −5°, 3 px offset) + "Permission Slip" in Archivo | `index.html:16-20`, `style.css:8-11` | persistent top frame on every film-built shot (S03, S04, S05, S07–S11, S15, S16, S18), so cuts between captured console and film-built shots don't jump |
| Footer: hatch mark + "QNX 8.0 · QEMU · simulated arm (MuJoCo), bus & button · scripted stand-in policy" | `index.html:58`, `style.css:95-96` | persistent bottom frame on every shot, unchanged text (it's part of the UI; VIDEO-PLAN allows it) |
| Stamp (`.stamp.allowed` / `.stamp.refused`) with ink-grain mask | `ui/v2/app.js:126-128`, `style.css:40-46`, `ui/v2/assets/ink.css:2` | every verdict laid over arm footage (S09 ×3, S15), the proof stubs (S16), the end card (S18) |
| Stamp landing: `@keyframes land` (opacity 0→1, scale 1.12→1, translate −12 px→0), `.26s cubic-bezier(.2,.72,.32,1.2)`, rotation −8°, origin 35% 60% | `style.css:40,46` | the film's signature transition: anything that "arrives" lands like a stamp |
| Move card: white card, 3 px rule, 6 px shadow, card head with icon + Archivo title + Plex chip, technical line in Plex under a 3 px rule | `index.html:32-37`, `style.css:31-37,47` | the "Cell camera" card that holds the MuJoCo footage (head "Cell camera", chip "SO-101") and the terminal card (head "QNX console", chip "e2e · secpol" or "selftest") |
| Job ticket: yellow, 3 px rule, notched tear at 74% with dashed tear line, Plex label, Archivo job name, barcode (Code 39 of the real job + permit), stub | `index.html:38-45`, `style.css:49-72`, `app.js:170-200` | title card (S03), lower-third (S04), proof stubs (S16), end card (S18) |
| Cell button plate: lilac, screwed corners, pink cap | `app.js:129-131`, `style.css:73-79` | S13 as captured; the 3 px press-in is the only film animation added to it |
| Proof line: dark bar, fingerprint icon, mono text, dim hash | `app.js:277`, `style.css:94,102` | S14 as captured |
| Pressed button state: `translate(3px,3px)` with the shadow removed | `style.css:26` | the "press" transition (below) |

The earlier `film/v2/card.html` (from a previous pass, left untouched) still carries the old brand
("SA" mark, "Sleeper Agent"). Don't reuse it as is: build new cards from this table so the brand
reads **Permission Slip** everywhere.

## Film elements, element by element

- **Title card (S03):** paper background, mast and footer in place. Centre: a 1100×560 job ticket.
  Label `JOB TICKET` (Plex 19 px, +.11 em), job name **PERMISSION SLIP** (Archivo 108 px,
  uppercase, −.075 em), line "Block → tray A" (Instrument 35 px, 650), barcode encoding `A1`
  (same encoder as `app.js:171-184`), tear line, stub `PROPOSED` / **Tray B** with a small NOPE stamp
  (stamp font-size 49 px) already on it. The ticket lands with the stamp keyframes, 0.26 s.
- **Lower-third (S04):** a ticket stub only: yellow, 3 px rule, notched left edge, 6 px drop-shadow,
  560×120 at bottom-left (64 px from the left, 140 px above the footer). Label `INSPECTOR` (Plex),
  value "Says no for a living." (Archivo 40 px, −.065 em). It slides up 24 px and settles with the
  stamp curve; it leaves by "tearing" (the stub drops 40 px and fades in 6 frames).
- **Captions (S05 only; the film is otherwise caption-free):** the move card's technical strip:
  `--white`, 3 px top rule, Instrument Sans 500, 30 px, ink, left-aligned with the card's padding.
  Never a free-floating subtitle.
- **Callout (S07, S10):** 3 px ink ring with a 4 px hard ink shadow, drawn clockwise over 10 frames;
  a leader line in `#565b4e` and a Plex label in the tray-label style (`app.js:91-92`).
- **Terminal card (S11, S16):** a move card whose body is `--white` with Plex 26 px lines, ink text,
  1.5 line-height. Typing reveals whole lines (no character-by-character cursor theatre). "cannot"
  gets a 4 px `--pink` underline; the "only door" and "no authority" lines get a full-width
  `--mint` band behind the text. Crop out any line that shows the old "Sleeper Agent" banner.
- **Proof stubs (S16):** three ticket stubs (as the lower-third, 620×110), stacked with 18 px
  gaps, each landing with the stamp curve 0.4 s apart; label in Plex, value in Archivo 44 px, a
  stamp (font-size 49 px) on the right end.
- **Cell camera card (footage):** footage cropped to 1280×784 sits in the card body; card head
  "Cell camera" with the `aperture` icon, chip "SO-101"; technical line under it carries the run's
  status in Plex. Card occupies the console's left grid column (2.15fr), the ticket sits in the
  right column, exactly as `style.css:30` lays them out, so it reads as the same screen.
- **End card (S18):** ticket centred, label `PERMISSION SLIP`, name "Inspected." (Archivo 108 px),
  tagline (Instrument 35 px, 650), barcode, stub `NEXT JOB` / "Awaiting grant"; a large mint OK
  stamp (font-size 160 px) lands across the ticket at 2.8 s.

## Transitions (three, and only these)

1. **Hard cut on the beat.** Default between shots. Cuts land on stamp hits, never mid-word.
2. **Stamp land.** Overlays (stamps, stubs, title ticket, lower-third) arrive with the console's
   `land` keyframes; on a heavy NOPE add a 4-frame, 6 px camera shake of the whole frame.
3. **Press.** Leaving a film-built card into a captured console shot: the card does the pressed
   button move (`translate(3px,3px)`, shadow to 0) over 3 frames, then hard cut. Used at S03→S04,
   S13→S14 (synced with the button press), S17→S18.

No dissolves, wipes, zoom-blurs or light leaks. Pushes are slow (≤ 0.15 scale over a shot),
linear-in/ease-out, and never crop the ticket's title or the stamp.

## Arm footage vs console colours

The console plates are the same MuJoCo model re-coloured (`ui/v2/tools/prepare.py:40-59`: mint arm
`.32 .73 .59`, tray A gold `.92 .78 .48`, tray B lilac `.77 .70 .85`). The closed-loop footage uses
the default scene (yellow arm, tray A blue, tray B orange). Until the `--studio` capture gap in
`SCRIPT.md` is closed, keep the footage's burned-in "TRAY A / TRAY B" labels visible in every arm
shot and never put an arm shot and a console plate side by side with trays unlabelled.

## Safe areas and layout

1920×1080, 30 fps. Page padding 64 px left/right (the console's `--pad` at this width); mast
84 px; footer 66 px. Text never closer than 64 px to an edge. Everything must also read on a phone:
smallest on-screen text in film-built cards is 26 px (Plex terminal lines).
