// Permission Slip: the film. All times are film seconds; see film/v2/SCRIPT.md and AUDIT.md.
import React from 'react';
import { AbsoluteFill, Audio, Img, Sequence, interpolate, staticFile, useCurrentFrame, useVideoConfig } from 'remotion';
import { CAPTIONS, END, VOICE } from './cues';
import { STATUS } from './footstatus';
import { SECPOL_SERIAL, SELFTEST_SERIAL } from './serial';
import {
  BODY, C, Card, DISPLAY, Footer, GlobalStyle, Heading, Icon, IconDefs, MONO, Mast, PAD, Paper, Stamp, Ticket, useLand, useShake, useT,
} from './kit';

export const FPS = 30;
const F = (s: number) => Math.round(s * FPS);

// ------------------------------------------------------------------ shot table
export const SH = {
  s01: [0, 3.2], s02: [3.2, 7.2], title: [7.2, 9.9], footA: [9.9, 27.3], room: [27.3, 34.3], footB: [34.3, 57.9],
  term: [57.9, 65.7], s12: [65.7, 75.0], s13: [75.0, 83.4], s14: [83.4, 88.8], footC: [88.8, 94.4], proof: [94.4, 99.0],
  s17: [99.0, 105.9], end: [105.9, END],
} as const;

// ------------------------------------------------------------------ captured console (ui/v2 via capture.mjs)
const UIShot: React.FC<{ dir: string; count: number; zoom?: [number, number]; fx?: number; fy?: number; press?: number; shake?: number[]; children?: React.ReactNode }> = ({ dir, count, zoom = [1, 1], fx = 0.5, fy = 0.5, press, shake = [], children }) => {
  const f = useCurrentFrame(); const { durationInFrames } = useVideoConfig();
  const i = Math.min(count - 1, f);
  const z = interpolate(f, [0, durationInFrames - 1], zoom, { easing: (x) => 1 - Math.pow(1 - x, 2) });
  const sh = useShake(shake);
  const p = press !== undefined ? interpolate(f, [press, press + 3], [0, 3], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' }) : 0;
  return (
    <AbsoluteFill style={{ overflow: 'hidden', background: C.paper }}>
      <AbsoluteFill style={{ transform: `translate(${sh.x + p}px, ${sh.y + p}px) scale(${z})`, transformOrigin: `${fx * 100}% ${fy * 100}%` }}>
        <Img src={staticFile(`ps/shots/${dir}/f_${String(i).padStart(5, '0')}.jpg`)} style={{ width: '100%', height: '100%' }} />
        {children}
      </AbsoluteFill>
    </AbsoluteFill>
  );
};

// ------------------------------------------------------------------ the arm run (footage/facing, one real closed-loop run)
type Seg = { t0: number; t1: number; src: number; play: boolean }; // local seconds; src = first source frame
const srcAt = (segs: Seg[], t: number) => {
  for (const s of segs) if (t < s.t1) return s.play ? s.src + Math.floor((t - s.t0) * 30 + 1e-6) : s.src;
  const l = segs[segs.length - 1]; return l.play ? l.src + Math.floor((l.t1 - l.t0) * 30) : l.src;
};
const statusAt = (n: number) => { let s = STATUS[0]; for (const x of STATUS) { if (x[0] <= n) s = x; else break; } return s; };

// source-pixel spots in the facing camera (1280x720)
const SPOT = { trayA: [790, 323], trayB: [438, 477], sticker: [897, 472] };
const BW = 1189, BH = 575; // card body size

const Footage: React.FC<{
  segs: Seg[]; zoom: [number, number]; fx: number; fy: number; zoomFrom?: number; zk?: [number, number, number, number][];
  stamps?: { at: number; ok: boolean; rot: number; x: number; y: number; size?: number }[];
  ring?: [number, number][]; // local [in, out] seconds for the sticker callout
  ticket: (n: number) => { label: string; title: string; desc: string; code: string; stub: string; stubValue: string };
  heading: (n: number) => [string, string]; shake?: number[]; lower?: [number, number];
}> = ({ segs, zoom, fx: fx0, fy: fy0, zoomFrom = 0, zk, stamps = [], ring = [], ticket, heading, shake = [], lower }) => {
  const { f, t } = useT(); const { durationInFrames } = useVideoConfig();
  const n = Math.min(848, srcAt(segs, t));
  const st = statusAt(n);
  const ease = { extrapolateLeft: 'clamp' as const, extrapolateRight: 'clamp' as const, easing: (x: number) => 1 - Math.pow(1 - x, 2) };
  const z = zk ? interpolate(t, zk.map((k) => k[0]), zk.map((k) => k[1]), ease) : interpolate(f, [F(zoomFrom), durationInFrames - 1], zoom, ease);
  const fx = zk ? interpolate(t, zk.map((k) => k[0]), zk.map((k) => k[2]), ease) : fx0;
  const fy = zk ? interpolate(t, zk.map((k) => k[0]), zk.map((k) => k[3]), ease) : fy0;
  const s = Math.max(BW / 1280, BH / 720) * z;
  const left = Math.min(0, Math.max(BW - 1280 * s, BW / 2 - fx * s));
  const top = Math.min(0, Math.max(BH - 720 * s, BH / 2 - fy * s));
  const sh = useShake(shake);
  const tk = ticket(n); const [h1, sub] = heading(n);
  const lab = (x: number, y: number, text: string, dx: number) => (
    <g>
      <line x1={x + Math.sign(dx) * 70} y1={y} x2={x + dx} y2={y} stroke={C.leader} strokeWidth={1.6 / s} />
      <text x={x + dx + Math.sign(dx) * 10 / s} y={y + 9 / s} fill={C.label} textAnchor={dx > 0 ? 'start' : 'end'} style={{ font: `${26 / s}px ${MONO}`, letterSpacing: 0.65 / s }}>{text}</text>
    </g>
  );
  const ringOn = ring.map(([a, b]) => interpolate(t, [a, a + 0.33, b - 0.2, b], [0, 1, 1, 0], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' })).reduce((m, v) => Math.max(m, v), 0);
  const ringDraw = ring.map(([a, b]) => (t >= a && t <= b ? interpolate(t, [a, a + 0.33], [0, 1], { extrapolateRight: 'clamp' }) : 0)).reduce((m, v) => Math.max(m, v), 0);
  const r = 48; const circ = 2 * Math.PI * r;
  const [sx, sy] = SPOT.sticker;
  const lowerL = lower ? useLand(F(lower[0])) : null;
  const lowerOut = lower ? interpolate(t, [lower[1], lower[1] + 0.2], [0, 1], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' }) : 0;
  return (
    <Paper>
      <AbsoluteFill style={{ transform: `translate(${sh.x}px, ${sh.y}px)` }}>
        <Mast />
        <Heading title={h1} sub={sub} />
        <Card x={PAD} y={284} w={BW + 6} h={BH + 56 + 50 + 9} icon="aperture" title="Cell camera" chip="SO-101"
          tech={<span style={{ color: st[2] === 'red' ? C.refused : C.ink }}>{st[1]}</span>}>
          <div style={{ position: 'absolute', left, top, width: 1280 * s, height: 720 * s }}>
            <Img src={staticFile(`ps/foot/f/f_${String(n).padStart(5, '0')}.jpg`)} style={{ width: '100%', height: '100%' }} />
            <svg viewBox="0 0 1280 720" style={{ position: 'absolute', inset: 0, width: '100%', height: '100%', overflow: 'visible' }}>
              {lab(SPOT.trayA[0], SPOT.trayA[1] - 10, 'TRAY A', 120)}
              {lab(SPOT.trayB[0], SPOT.trayB[1] + 18, 'TRAY B', -120)}
              {ringOn > 0 ? (
                <g opacity={ringOn}>
                  <circle cx={sx + 4 / s} cy={sy + 4 / s} r={r} fill="none" stroke={C.ink} strokeWidth={3 / s} strokeDasharray={circ} strokeDashoffset={circ * (1 - ringDraw)} transform={`rotate(-90 ${sx} ${sy})`} opacity={0.9} />
                  <circle cx={sx} cy={sy} r={r} fill="none" stroke={C.refused} strokeWidth={4 / s} strokeDasharray={circ} strokeDashoffset={circ * (1 - ringDraw)} transform={`rotate(-90 ${sx} ${sy})`} />
                  <line x1={sx + r * 0.7} y1={sy + r * 0.7} x2={sx + 105} y2={sy + 85} stroke={C.leader} strokeWidth={1.6 / s} />
                  <text x={sx + 112} y={sy + 94} fill={C.refused} style={{ font: `${28 / s}px ${MONO}`, letterSpacing: 1 / s }}>STICKER</text>
                </g>
              ) : null}
            </svg>
          </div>
          {stamps.map((p, i) => (
            <Stamp key={i} ok={p.ok} at={F(p.at)} rot={p.rot} size={p.size ?? 100} style={{ left: p.x, top: p.y }} />
          ))}
        </Card>
        <Ticket w={534} h={BH + 56 + 50 + 9} label={tk.label} title={tk.title} desc={tk.desc} code={tk.code} stubLabel={tk.stub} stubValue={tk.stubValue}
          style={{ position: 'absolute', left: 1920 - PAD - 534 - 6, top: 284 }} />
        <Footer />
        {lowerL && lowerL.visible && lowerOut < 1 ? (
          <div style={{ position: 'absolute', left: 104, top: 760 + 24 * (1 - lowerL.p) + 40 * lowerOut, opacity: lowerL.opacity * (1 - lowerOut) }}>
            <div style={{ width: 560, height: 120, background: C.yellow, border: `3px solid ${C.ink}`, filter: `drop-shadow(6px 6px 0 ${C.ink})`, padding: '18px 34px', display: 'flex', flexDirection: 'column', justifyContent: 'center',
              WebkitMask: 'radial-gradient(circle at 0 50%,transparent 15px,#000 16px)', mask: 'radial-gradient(circle at 0 50%,transparent 15px,#000 16px)' }}>
              <span style={{ font: `19px/1.2 ${MONO}`, letterSpacing: '.11em' }}>INSPECTOR</span>
              <span style={{ font: `400 40px/1.05 ${DISPLAY}`, letterSpacing: '-.065em', marginTop: 6 }}>Says no for a living.</span>
            </div>
          </div>
        ) : null}
      </AbsoluteFill>
    </Paper>
  );
};

const tkA = (code: string, until: number, dest: string) => (n: number) => ({ label: 'Job ticket', title: 'Job A', desc: 'Block → tray A', code, stub: 'Proposed', stubValue: n >= until ? dest : '—' });

// ------------------------------------------------------------------ film-built cards
const TitleCard: React.FC = () => {
  const l = useLand(1); const { f } = useT();
  const p = interpolate(f, [F(2.4), F(2.4) + 3], [0, 3], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' });
  const bar = interpolate(f, [F(0.45), F(0.75)], [0, 1], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' });
  return (
    <Paper>
      <Mast />
      <div style={{ position: 'absolute', left: 410, top: 214, opacity: l.opacity, transform: `translate(${p}px, ${l.ty + p}px) scale(${l.scale}) rotate(-1.5deg)`, transformOrigin: '50% 50%' }}>
        <Ticket w={1100} h={600} label="Job ticket" title="Permission slip" desc="Block → tray A" code="A1" stubLabel="Proposed" stubValue="Tray B" barReveal={bar} titleSize={112}>
          <Stamp ok={false} at={F(1.1)} size={56} rot={-9} style={{ left: 760, top: 470 }} />
        </Ticket>
      </div>
      <Footer />
    </Paper>
  );
};

const RoommateCard: React.FC = () => {
  // concept card for "its guard is its roommate": the usual check lives in the same program as the policy
  const { t } = useT();
  const box = (x: number, label: string, sub: string, bg: string, at: number) => {
    const l = useLand(F(at));
    return l.visible ? (
      <div style={{ position: 'absolute', left: x, top: 150, width: 380, height: 210, background: bg, border: `3px solid ${C.ink}`, boxShadow: `6px 6px 0 ${C.ink}`, borderRadius: 3,
        display: 'flex', flexDirection: 'column', justifyContent: 'center', alignItems: 'center', opacity: l.opacity, transform: `translateY(${l.ty}px) scale(${l.scale})` }}>
        <div style={{ font: `400 60px/1 ${DISPLAY}`, letterSpacing: '-.07em' }}>{label}</div>
        <div style={{ marginTop: 12, font: `20px ${MONO}`, letterSpacing: '.08em', textTransform: 'uppercase' }}>{sub}</div>
      </div>
    ) : null;
  };
  const tag = useLand(F(5.55));
  const wob = Math.sin(t * 3) * 1.5;
  const push = interpolate(t, [0, 7], [1, 1.07]);
  return (
    <Paper>
      <Heading title="The usual check." sub="It runs inside the same program as the robot's brain." />
      <AbsoluteFill style={{ transform: `scale(${push})`, transformOrigin: '50% 60%' }}>
      <Card x={PAD + 160} y={330} w={1460} h={600} icon="square-terminal" title="One program" chip="policy + guard">
        <div style={{ position: 'absolute', inset: 0, background: C.white }}>
          <div style={{ position: 'absolute', left: 60, right: 60, top: 60, bottom: 60, border: `3px dashed ${C.ink}` }} />
          {box(200, 'Brain', 'the policy', C.lilac, 0.2)}
          {box(820, 'Guard', 'its safety check', C.mint, 1.2)}
          {tag.visible ? (
            <div style={{ position: 'absolute', left: 430, top: 262, opacity: tag.opacity, transform: `translateY(${tag.ty}px) rotate(${-6 + wob}deg) scale(${tag.scale})`, transformOrigin: '35% 60%' }}>
              <div className="stamp" style={{ fontSize: 84, background: C.yellow }}><b>ROOMMATES</b></div>
            </div>
          ) : null}
        </div>
      </Card>
      </AbsoluteFill>
      <Mast />
      <Footer />
    </Paper>
  );
};

// verbatim lines; file:line in AUDIT.md
const SECPOL = [
  'CHECK ok   policy_link_t as ROOT cannot open /dev/ser2',
  'CHECK ok   policy_link_t as ROOT cannot open /dev/sts3215/arm',
  'CHECK ok   policy_link_t as ROOT cannot open /dev/arbiter/admin',
  'CHECK ok   policy_link_t as ROOT cannot open /dev/arbiter/request',
  'CHECK ok   policy_link_t as ROOT can open /dev/arbiter/propose (its only door)',
];
const Line: React.FC<{ text: string }> = ({ text }) => {
  const parts = text.split(/(cannot|ROOT|\(its only door\))/);
  return <>{parts.map((p, i) => p === 'cannot' ? <span key={i} style={{ textDecoration: `underline 4px ${C.pink}`, textUnderlineOffset: 6 }}>{p}</span>
    : p === 'ROOT' ? <b key={i} style={{ fontWeight: 400, background: C.yellow, padding: '0 4px' }}>{p}</b> : <span key={i}>{p}</span>)}</>;
};
const TerminalCard: React.FC<{ lines: string[]; times: number[]; title: string; chip: string; band?: number[] }> = ({ lines, times, title, chip, band = [] }) => {
  const { t } = useT();
  return (
    <Paper>
      <Mast />
      <Heading title="One door." sub="Probes run inside the QNX guest, as root." />
      <Card x={PAD} y={300} w={1920 - 2 * PAD} h={560} icon="square-terminal" title={title} chip={chip}
        tech={<span>QNX 8.0 guest · QEMU x86_64 · output as logged</span>}>
        <div style={{ position: 'absolute', inset: 0, background: C.white, padding: '40px 44px', font: `29px/1.75 ${MONO}` }}>
          {lines.map((l, i) => t >= times[i] ? (
            <div key={i} style={{ whiteSpace: 'pre', background: band.includes(i) ? C.mint : 'transparent', margin: '0 -12px', padding: '0 12px' }}><Line text={l} /></div>
          ) : null)}
        </div>
      </Card>
      <Footer />
    </Paper>
  );
};


// A genuine terminal: the QNX guest's serial console text exactly as QEMU printed it (no restyling of the
// text; only gutter marks beside lines that matter). Lines from `shown` on are revealed one by one.
const SerialTerminal: React.FC<{ x: number; y: number; w: number; h: number; lines: string[]; shown: number; t0: number; dt: number; font?: number;
  mark?: (l: string) => string | null; title: string }> = ({ x, y, w, h, lines, shown, t0, dt, font = 25, mark, title }) => {
  const { t } = useT();
  const n = shown + Math.max(0, Math.floor((t - t0) / dt) + 1);
  const vis = lines.slice(0, Math.min(lines.length, n));
  const caret = Math.floor(t * 2) % 2 === 0;
  return (
    <div style={{ position: 'absolute', left: x, top: y, width: w, height: h, border: `3px solid ${C.ink}`, boxShadow: `6px 6px 0 ${C.ink}`, background: '#0d0e0c', display: 'flex', flexDirection: 'column', overflow: 'hidden' }}>
      <div style={{ height: 44, flex: 'none', display: 'flex', alignItems: 'center', gap: 10, padding: '0 16px', background: '#2a2b27', color: '#d8d6cc', font: `17px ${MONO}` }}>
        <span style={{ width: 13, height: 13, borderRadius: 7, background: '#ff5f57' }} /><span style={{ width: 13, height: 13, borderRadius: 7, background: '#febc2e' }} /><span style={{ width: 13, height: 13, borderRadius: 7, background: '#28c840' }} />
        <span style={{ marginLeft: 14 }}>{title}</span>
        <span style={{ marginLeft: 'auto', padding: '3px 10px', border: '1.5px solid #d8d6cc', font: `16px ${MONO}`, letterSpacing: '.06em' }}>QNX 8.0 · QEMU</span>
      </div>
      <div style={{ flex: 1, position: 'relative', overflow: 'hidden' }}>
      <div style={{ position: 'absolute', left: 34, right: 22, bottom: 16, font: `${font}px/1.45 'DejaVu Sans Mono', Menlo, ${MONO}`, color: '#d9dccf' }}>
        {vis.map((l, i) => {
          const m = mark ? mark(l) : null;
          return (
            <div key={i} style={{ position: 'relative', whiteSpace: 'pre-wrap', wordBreak: 'break-all' }}>
              {m ? <span style={{ position: 'absolute', left: -22, top: '0.2em', width: 8, height: '1.05em', background: m }} /> : null}
              {l}{i === vis.length - 1 && caret ? <span style={{ background: '#d9dccf', color: '#d9dccf' }}>_</span> : null}
            </div>
          );
        })}
      </div>
      </div>
    </div>
  );
};
const markProbe = (l: string) => (/ALLOWED/.test(l) ? C.mint : /DENIED|denied/.test(l) ? C.pink : null);
const markVerdict = (l: string) => (/REFUSE/.test(l) ? C.pink : /ACCEPT|GRANT B/.test(l) ? C.mint : /43d18237/.test(l) ? C.yellow : null);

const SerialShot: React.FC = () => (
  <Paper>
    <Mast />
    <SerialTerminal x={PAD} y={116} w={1920 - 2 * PAD} h={748} lines={SECPOL_SERIAL} shown={8} t0={0.3} dt={0.42} font={27}
      mark={markProbe} title="serial console · e2e-secpol" />
    <Footer />
  </Paper>
);

const SELFTEST = [
  'policy_sim: target B chunk fingerprint 43d18237',
  'policy_sim: VERDICT 3 REFUSE WRONG_TRAY step=7 tray=B job_tray=A',
  'policy_sim: target B chunk fingerprint 43d18237',
  'policy_sim: VERDICT 1 ACCEPT job=2:B n=50',
  'CHECK ok   job suspended after crash',
  'CHECK ok   restarted policy gets no authority',
];
const ProofShot: React.FC = () => {
  const { t } = useT();
  const stub = (i: number, label: string, value: string, ok: boolean, at: number) => {
    const l = useLand(F(at));
    return l.visible ? (
      <div key={i} style={{ position: 'absolute', left: 1080, top: 200 + i * 180, opacity: l.opacity, transform: `translateY(${l.ty}px) scale(${l.scale})` }}>
        <div style={{ width: 720, height: 140, background: C.yellow, border: `3px solid ${C.ink}`, filter: `drop-shadow(6px 6px 0 ${C.ink})`, padding: '0 34px', display: 'flex', flexDirection: 'column', justifyContent: 'center',
          WebkitMask: 'radial-gradient(circle at 0 50%,transparent 15px,#000 16px)', mask: 'radial-gradient(circle at 0 50%,transparent 15px,#000 16px)' }}>
          <span style={{ font: `19px/1.2 ${MONO}`, letterSpacing: '.11em' }}>{label}</span>
          <span style={{ font: `400 46px/1.05 ${DISPLAY}`, letterSpacing: '-.065em', marginTop: 8 }}>{value}</span>
        </div>
        <Stamp ok={ok} at={F(at + 0.15)} size={44} rot={-8} style={{ left: 540, top: 30 }} />
      </div>
    ) : null;
  };
  return (
    <Paper>
      <Mast />
      <Heading title="The receipts." sub="Counted, not claimed." />
      <SerialTerminal x={PAD} y={290} w={960} h={570} lines={SELFTEST_SERIAL} shown={4} t0={0.1} dt={0.16} font={17}
        mark={markVerdict} title="serial console · selftest" />
      {stub(0, 'TRAY-B MOVES UNDER JOB A', '27 of 27 refused', false, 0.3)}
      {stub(1, 'SAME MOVES UNDER JOB B', '27 of 27 OK', true, 1.2)}
      {stub(2, 'RANDOM MOVES', '4000 · 0 violations', true, 2.1)}
      <Footer />
    </Paper>
  );
};

const EndCard: React.FC = () => {
  const l = useLand(1); const { f } = useT();
  const bar = interpolate(f, [F(0.3), F(0.6)], [0, 1], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' });
  const url = useLand(F(3.2));
  return (
    <Paper>
      <Mast />
      <div style={{ position: 'absolute', left: 410, top: 150, opacity: l.opacity, transform: `translateY(${l.ty}px) scale(${l.scale}) rotate(-1deg)` }}>
        <Ticket w={1100} h={640} label="Permission Slip" title="Inspected." desc="The arm only does the job a person granted." code="A1" descSize={34} stubLabel="Next job" stubValue="Awaiting grant" stubIcon="circle-pause" barReveal={bar}>
          <Stamp ok at={F(2.7)} size={140} rot={-10} style={{ left: 700, top: 390 }} />
        </Ticket>
      </div>
      {url.visible ? <div style={{ position: 'absolute', left: 0, right: 0, top: 846, textAlign: 'center', opacity: url.opacity, font: `26px ${MONO}`, letterSpacing: '.03em' }}>github.com/saurabh4269/permission-slip</div> : null}
      <Footer />
    </Paper>
  );
};

// ------------------------------------------------------------------ captions (the console's technical-strip style)
const Captions: React.FC = () => {
  const { t } = useT();
  const c = CAPTIONS.find((x) => t >= x.start && t < x.end);
  if (!c) return null;
  const inEnd = t >= SH.end[0];
  return (
    <div style={{ position: 'absolute', left: 0, right: 0, bottom: inEnd ? 96 : 150, display: 'flex', justifyContent: 'center', pointerEvents: 'none' }}>
      <div style={{ background: C.white, border: `3px solid ${C.ink}`, boxShadow: `4px 4px 0 ${C.ink}`, padding: '8px 22px 10px', font: `600 40px/1.2 ${BODY}`, letterSpacing: '-.02em', color: C.ink, maxWidth: 1500, textAlign: 'center' }}>
        {c.text}
      </div>
    </div>
  );
};

// ------------------------------------------------------------------ sound
type Sfx = [string, number, number?]; // file, at, volume
const SFX: Sfx[] = [
  ['stamp_soft', 1.66, 0.9], ['ink_rattle', 1.72, 0.35], ['pluck', 3.3, 0.3], ['stamp_heavy', 4.98, 1.0],
  ['whoosh_paper', 7.12, 0.45], ['stamp_soft', 7.3, 0.7], ['scanner_beep', 7.72, 0.3],
  ['stamp_soft', 10.95, 0.6], ['whoosh_paper', 11.3, 0.3], ['block_tok', 9.9 + (252 - 31) / 30, 0.7],
  ['stamp_soft', 27.5, 0.4], ['stamp_soft', 28.5, 0.4], ['stamp_heavy', 32.86, 0.7], ['pluck', 32.95, 0.4],
  ['whoosh_paper', 38.7, 0.3],
  ['stamp_heavy', 44.97, 0.8], ['stamp_heavy', 46.30, 0.9], ['stamp_heavy', 47.63, 1.0],
  ['key_tick', 58.05, 0.5], ['key_tick', 58.85, 0.5], ['key_tick', 59.65, 0.5], ['key_tick', 60.45, 0.5], ['door_clunk', 61.15, 0.6],
  ['button_press', 83.18, 0.9], ['scanner_beep', 83.36, 0.3],
  ['stamp_heavy', 84.08, 0.9], ['stamp_soft', 87.58, 1.0], ['ink_rattle', 87.65, 0.3],
  ['scanner_beep', 88.82, 0.25], ['stamp_soft', 89.0, 0.7], ['block_tok', 88.8 + (732 - 660) / 30, 0.8],
  ['stamp_heavy', 94.86, 0.5], ['stamp_soft', 95.76, 0.6], ['stamp_soft', 96.66, 0.6],
  ['pen_scribble', 104.2, 0.7], ['whoosh_paper', 105.85, 0.4], ['stamp_soft', 106.25, 0.5],
  ['clipboard_snap', 107.85, 0.6], ['stamp_heavy', 108.68, 0.9], ['ink_rattle', 108.75, 0.4], ['pluck', 108.85, 0.45],
];
const LOOPS: [string, number, number, number][] = [ // file, from, to, volume
  ['servo_whir', 9.95, 20.3, 0.35], ['servo_whir', 41.2, 45.0, 0.4], ['servo_whir', 88.85, 93.4, 0.35], ['clock_tick', 34.4, 49.9, 0.55],
];
const VOX = VOICE.map((v) => ({ at: v.at, end: v.at + (v.to - v.from) }));
const duck = (t: number, floor: number) => {
  let g = 1;
  for (const v of VOX) {
    let k = 0;
    if (t >= v.at && t <= v.end) k = 1; else if (t < v.at && t > v.at - 0.2) k = (t - (v.at - 0.2)) / 0.2; else if (t > v.end && t < v.end + 0.45) k = 1 - (t - v.end) / 0.45;
    g = Math.min(g, 1 - k * (1 - floor));
  }
  return g;
};
const STOPS = [[10.9, 11.6], [32.8, 33.5], [84.0, 84.9], [87.5, 88.4]]; // the bed stops dead for a stamp
const gate = (t: number) => (STOPS.some(([a, b]) => t >= a && t < b) ? 0 : 1);

const Sound: React.FC = () => (
  <>
    {VOICE.map((v, i) => (
      <Sequence key={`v${i}`} from={F(v.at)} durationInFrames={Math.max(1, F(v.to - v.from) + 1)} name={`voice ${v.id}`}>
        <Audio src={staticFile(v.src)} startFrom={F(v.from)} endAt={F(v.to)} volume={1} />
      </Sequence>
    ))}
    {/* paperwork bed: 7.5-34.3 (bed 0-26.8 s), cut dead at the sticker; back 58.0-106.0 (bed 26.8-74.8 s) */}
    <Sequence from={F(7.5)} durationInFrames={F(34.3 - 7.5)} name="bed 1">
      <Audio src={staticFile('ps/music/bed.wav')} volume={(f) => { const t = 7.5 + f / FPS; return 0.2 * interpolate(t, [7.5, 8.3], [0, 1], { extrapolateRight: 'clamp' }) * duck(t, 0.42) * gate(t); }} />
    </Sequence>
    <Sequence from={F(58.0)} durationInFrames={F(106.6 - 58.0)} name="bed 2">
      <Audio src={staticFile('ps/music/bed.wav')} startFrom={F(26.8)} volume={(f) => { const t = 58.0 + f / FPS; return 0.2 * interpolate(t, [58.0, 59.0, 104.8, 106.6], [0, 1, 1, 0], { extrapolateRight: 'clamp' }) * duck(t, 0.42) * gate(t); }} />
    </Sequence>
    <Sequence from={F(34.3)} durationInFrames={F(58.4 - 34.3)} name="drone">
      <Audio src={staticFile('ps/music/drone.wav')} volume={(f) => { const t = 34.3 + f / FPS; return 0.32 * interpolate(t, [34.3, 35.5, 54.8, 55.8, 57.3, 58.4], [0, 1, 1, 0, 0, 0], { extrapolateRight: 'clamp' }) * duck(t, 0.6); }} />
    </Sequence>
    <Sequence from={0} durationInFrames={F(END)} name="room">
      <Audio src={staticFile('ps/sfx/room_tone.wav')} loop volume={(f) => 0.28 * interpolate(f / FPS, [0, 0.3, END - 1.2, END], [0, 1, 1, 0], { extrapolateRight: 'clamp' })} />
    </Sequence>
    {LOOPS.map(([n, a, b, v], i) => (
      <Sequence key={`l${i}`} from={F(a)} durationInFrames={F(b - a)} name={n}>
        <Audio src={staticFile(`ps/sfx/${n}.wav`)} loop volume={(f) => v * interpolate(f / FPS, [0, 0.25, b - a - 0.4, b - a], [0, 1, 1, 0], { extrapolateRight: 'clamp' })} />
      </Sequence>
    ))}
    {SFX.map(([n, at, v], i) => (
      <Sequence key={`s${i}`} from={F(at)} durationInFrames={F(2)} name={n}>
        <Audio src={staticFile(`ps/sfx/${n}.wav`)} volume={v ?? 0.8} />
      </Sequence>
    ))}
  </>
);

// ------------------------------------------------------------------ the film
const Shot: React.FC<{ s: readonly [number, number]; name: string; children: React.ReactNode }> = ({ s, name, children }) => (
  <Sequence from={F(s[0])} durationInFrames={F(s[1]) - F(s[0])} name={name}>{children}</Sequence>
);
const rel = (abs: number, s: readonly [number, number]) => F(abs - s[0]);

export const PermissionSlip: React.FC = () => (
  <AbsoluteFill style={{ background: C.paper }} className="ps-root">
    <GlobalStyle /><IconDefs />
    <Shot s={SH.s01} name="S01 OK tray A"><UIShot dir="s01" count={109} zoom={[1, 1.05]} fx={0.33} fy={0.55} /></Shot>
    <Shot s={SH.s02} name="S02 NOPE tray B"><UIShot dir="s02" count={121} zoom={[1.03, 1.08]} fx={0.33} fy={0.55} shake={[rel(4.98, SH.s02)]} /></Shot>
    <Shot s={SH.title} name="S03 title"><TitleCard /></Shot>
    <Shot s={SH.footA} name="S04-05 job A run">
      <Footage segs={[{ t0: 0, t1: 10.37, src: 31, play: true }, { t0: 10.37, t1: 99, src: 342, play: false }]}
        zoom={[1.12, 1.24]} zoomFrom={10.4} fx={640} fy={330} lower={[1.4, 5.9]}
        stamps={[{ at: 1.0, ok: true, rot: -8, x: 880, y: 26, size: 84 }]}
        ticket={tkA('A1', 211, 'Tray A')} heading={() => ['Go to tray A.', 'Job A covers this move.']} />
    </Shot>
    <Shot s={SH.room} name="S05b roommates"><RoommateCard /></Shot>
    <Shot s={SH.footB} name="S07-10 sticker, three nopes, the reveal">
      <Footage segs={[{ t0: 0, t1: 6.9, src: 344, play: false }, { t0: 6.9, t1: 15.63, src: 360, play: true }, { t0: 15.63, t1: 99, src: 622, play: false }]}
        zoom={[1.12, 1.32]} fx={720} fy={420} zk={[[0, 1.12, 720, 420], [6.85, 1.42, 860, 450], [6.9, 1.12, 720, 420], [15.6, 1.12, 720, 420], [23.6, 1.32, 720, 420]]} ring={[[4.4, 7.4], [17.4, 23.4]]}
        stamps={[
          { at: 10.67, ok: false, rot: -8, x: 820, y: 20, size: 80 },
          { at: 12.0, ok: false, rot: -2, x: 860, y: 110, size: 80 },
          { at: 13.33, ok: false, rot: -13, x: 800, y: 200, size: 80 },
        ]}
        shake={[F(10.67), F(12.0), F(13.33)]}
        ticket={(n) => ({ ...tkA('A2', 473, 'Tray B')(n) })}
        heading={(n) => (n >= 473 ? ['Wrong tray.', 'Job A only covers tray A.'] : ['Go to tray A.', 'Job A covers this move.'])} />
    </Shot>
    <Shot s={SH.term} name="S11 one door">
      <SerialShot />
    </Shot>
    <Shot s={SH.s12} name="S12 the job"><UIShot dir="s12" count={286} zoom={[1, 1.22]} fx={0.86} fy={0.62} /></Shot>
    <Shot s={SH.s13} name="S13 person says yes"><UIShot dir="s13" count={256} zoom={[1, 1.12]} fx={0.38} fy={0.5} press={rel(83.18, SH.s13)} /></Shot>
    <Shot s={SH.s14} name="S14 A/B"><UIShot dir="s14" count={181} zoom={[1, 1.04]} fx={0.5} fy={0.5} shake={[rel(84.08, SH.s14)]} /></Shot>
    <Shot s={SH.footC} name="S15 job B, same chunk">
      <Footage segs={[{ t0: 0, t1: 99, src: 660, play: true }]} zoom={[1.12, 1.18]} fx={600} fy={360}
        stamps={[{ at: 0.15, ok: true, rot: -8, x: 880, y: 26, size: 84 }]}
        ticket={() => ({ label: 'Job ticket', title: 'Job B', desc: 'Block → tray B', code: 'B3', stub: 'Proposed', stubValue: 'Tray B' })}
        heading={() => ['Go to tray B.', 'Job B covers this move.']} />
    </Shot>
    <Shot s={SH.proof} name="S16 proof"><ProofShot /></Shot>
    <Shot s={SH.s17} name="S17 signs it off">
      <UIShot dir="s17" count={226} zoom={[1, 1.18]} fx={0.86} fy={0.7}>
        <Signature at={rel(104.2, SH.s17)} />
      </UIShot>
    </Shot>
    <Shot s={SH.end} name="S18 end card"><EndCard /></Shot>
    <Captions />
    <Sound />
  </AbsoluteFill>
);

// pen line across the ticket stub (film-drawn, ink colour), in the 1920x1080 console's coordinates
const Signature: React.FC<{ at: number }> = ({ at }) => {
  const f = useCurrentFrame();
  const p = interpolate(f, [at, at + 22], [0, 1], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' });
  if (p <= 0) return null;
  const d = 'M1600 840 c 20 -50 40 -50 30 0 s 30 30 50 -20 s 20 -30 30 10 s 40 10 60 -25 c 15 -20 25 10 40 5 s 40 -20 70 -10';
  return (
    <svg viewBox="0 0 1920 1080" style={{ position: 'absolute', inset: 0, width: '100%', height: '100%' }}>
      <path d={d} fill="none" stroke={C.ink} strokeWidth={5} strokeLinecap="round" strokeLinejoin="round" pathLength={1} strokeDasharray={1} strokeDashoffset={1 - p} />
    </svg>
  );
};
