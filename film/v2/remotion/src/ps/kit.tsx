// Film-built pieces in the Permission Slip ui/v2 design (tokens, mast, footer, stamp, ticket, cards).
// Every size is the console's own clamp() value resolved at 1920x1080 (ui/v2/style.css).
import React from 'react';
import { AbsoluteFill, Easing, Img, interpolate, staticFile, useCurrentFrame, useVideoConfig } from 'remotion';
import { INK_CSS, LUCIDE } from './uiassets';

export const C = {
  ink: '#191a16', paper: '#fff8e9', white: '#fffdf5', yellow: '#ffdc42', pink: '#ff93b7', mint: '#8ee4b1',
  lilac: '#d0b8f7', camera: '#edead7', refused: '#9f1f51', allowed: '#1f4436', label: '#30352d', leader: '#565b4e',
};
export const MONO = 'Plex, ui-monospace, monospace';
export const DISPLAY = 'Archivo, Impact, sans-serif';
export const BODY = 'Instrument, Arial, sans-serif';
export const PAD = 65;

export const GlobalStyle: React.FC = () => (
  <style>{`
@font-face{font-family:Archivo;src:url(${staticFile('ps/fonts/archivo-black.woff2')}) format("woff2");font-weight:400}
@font-face{font-family:Instrument;src:url(${staticFile('ps/fonts/instrument-sans.woff2')}) format("woff2");font-weight:400 700}
@font-face{font-family:Plex;src:url(${staticFile('ps/fonts/ibm-plex-mono.woff2')}) format("woff2");font-weight:400}
.ps-root{color:${C.ink};font-family:${BODY};font-synthesis:none}
.ps-root .icon{display:inline-block;vertical-align:middle;width:1.1em;height:1.1em;fill:none;stroke:currentColor;stroke-width:2;stroke-linecap:round;stroke-linejoin:round;flex:none}
.stamp{position:relative;display:inline-grid;justify-items:stretch;padding:.07em .115em .085em;border:.045em solid ${C.ink};border-radius:.035em;box-shadow:.055em .055em 0 ${C.ink};font:400 118px/.86 ${DISPLAY};color:${C.ink}}
.stamp::before{position:absolute;content:"";inset:.035em;border:.013em solid ${C.ink};pointer-events:none}
.stamp b{font:inherit;letter-spacing:-.075em;padding:0 .075em .01em 0;text-align:center}
.stamp small{display:flex;justify-content:center;align-items:center;gap:.4em;margin:.26em .4em 0;padding-top:.18em;border-top:2px solid currentColor;font:700 .18em/1 ${BODY};letter-spacing:.2em;text-transform:uppercase}
.stamp small .icon{height:1em;width:1em;stroke-width:3}
${INK_CSS}
`}</style>
);

// The Lucide symbols the console inlines (ui/v2/assets/icons/sprite.js), once per frame.
export const IconDefs: React.FC = () => (
  <svg width={0} height={0} style={{ position: 'absolute' }} aria-hidden dangerouslySetInnerHTML={{ __html: `<defs>${LUCIDE}</defs>` }} />
);
export const Icon: React.FC<{ name: string; style?: React.CSSProperties; sw?: number }> = ({ name, style, sw }) => (
  <svg className="icon" viewBox="0 0 24 24" style={{ ...(sw ? { strokeWidth: sw } : {}), ...style }}><use href={`#glyph-${name}`} /></svg>
);

const landEase = Easing.bezier(0.2, 0.72, 0.32, 1.2);
// The console's @keyframes land (.26 s): opacity 0->1, scale 1.12->1, translate -12px->0.
export const useLand = (atFrame: number, dur = 8) => {
  const f = useCurrentFrame();
  const p = interpolate(f, [atFrame, atFrame + dur], [0, 1], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp', easing: landEase });
  return { visible: f >= atFrame, opacity: interpolate(f, [atFrame, atFrame + dur * 0.6], [0, 1], { extrapolateLeft: 'clamp', extrapolateRight: 'clamp' }), scale: 1.12 - 0.12 * p, ty: -12 * (1 - p), p };
};

export const Stamp: React.FC<{ ok: boolean; at: number; size?: number; rot?: number; style?: React.CSSProperties }> = ({ ok, at, size = 118, rot = -8, style }) => {
  const l = useLand(at);
  if (!l.visible) return null;
  return (
    <div style={{ position: 'absolute', transformOrigin: '35% 60%', opacity: l.opacity, transform: `translateY(${l.ty}px) rotate(${rot}deg) scale(${l.scale})`, ...style }}>
      <div className={`stamp ${ok ? 'allowed' : 'refused'}`} style={{ fontSize: size, background: ok ? C.mint : C.pink, minWidth: size * 2.4 }}>
        <b>{ok ? 'OK' : 'NOPE'}</b>
        <small><Icon name={ok ? 'check' : 'x'} />{ok ? 'Allowed' : 'Refused'}</small>
      </div>
    </div>
  );
};

// Code 39 bars, same encoder as ui/v2/app.js barcode().
const BARS: Record<string, number> = { '0': 0x034, '1': 0x121, '2': 0x061, '3': 0x160, '4': 0x031, '5': 0x130, '6': 0x070, '7': 0x025, '8': 0x124, '9': 0x064, A: 0x109, B: 0x049, '*': 0x094 };
export const Barcode: React.FC<{ value: string; width: number; height: number; reveal?: number }> = ({ value, width, height, reveal = 1 }) => {
  let x = 0; const rects: React.ReactNode[] = [];
  for (const ch of '*' + value + '*') {
    for (let bit = 8; bit >= 0; bit--) {
      const w = BARS[ch] & (1 << bit) ? 3 : 1;
      if (bit % 2 === 0) rects.push(<rect key={rects.length} x={x} width={w} height={30} />);
      x += w;
    }
    x++;
  }
  return (
    <div style={{ width: width * reveal, height, overflow: 'hidden' }}>
      <svg viewBox={`0 0 ${x} 30`} preserveAspectRatio="none" fill={C.ink} style={{ display: 'block', width, height }}>{rects}</svg>
    </div>
  );
};

// The yellow job ticket (index.html:38-45, style.css .ticket*), notched at 74 %.
export const Ticket: React.FC<{
  w: number; h: number; label: string; title: string; desc: string; code?: string; stubLabel: string; stubValue: string;
  stubIcon?: string; titleSize?: number; descSize?: number; barReveal?: number; children?: React.ReactNode; style?: React.CSSProperties;
}> = ({ w, h, label, title, desc, code, stubLabel, stubValue, stubIcon = 'route', titleSize = 108, descSize = 35, barReveal = 1, children, style }) => {
  const tearY = h * 0.74;
  const mask = `radial-gradient(circle at 0 ${tearY}px,transparent 15px,#000 16px) left / 51% 100% no-repeat, radial-gradient(circle at 100% ${tearY}px,transparent 15px,#000 16px) right / 51% 100% no-repeat`;
  return (
    <div style={{ position: 'relative', width: w, height: h, filter: `drop-shadow(6px 6px 0 ${C.ink})`, ...style }}>
      <div style={{ position: 'absolute', inset: 0, border: `3px solid ${C.ink}`, borderRadius: 3, overflow: 'hidden', WebkitMask: mask, mask,
        background: `radial-gradient(circle at 0 ${tearY}px,${C.ink} 0 18px,transparent 19px), radial-gradient(circle at 100% ${tearY}px,${C.ink} 0 18px,transparent 19px), ${C.yellow}`, backgroundOrigin: 'border-box' }}>
        <div style={{ position: 'absolute', left: 39, right: 39, top: 30, display: 'flex', justifyContent: 'space-between', alignItems: 'center' }}>
          <span style={{ font: `19px/1.2 ${MONO}`, letterSpacing: '.11em', textTransform: 'uppercase' }}>{label}</span>
          <Icon name="lock-keyhole" style={{ width: 33, height: 33 }} sw={2.4} />
        </div>
        <div style={{ position: 'absolute', left: 39, right: 30, top: 70, height: tearY - 70, display: 'flex', flexDirection: 'column', justifyContent: 'center' }}>
          <div style={{ font: `400 ${titleSize}px/.95 ${DISPLAY}`, letterSpacing: '-.075em', textTransform: 'uppercase' }}>{title}</div>
          <div style={{ marginTop: 10, fontSize: descSize, fontWeight: 650, letterSpacing: '-.045em' }}>{desc}</div>
          {code ? <div style={{ marginTop: 30 }}><Barcode value={code} width={205} height={45} reveal={barReveal} /></div> : null}
        </div>
        <div style={{ position: 'absolute', left: 0, right: 0, top: tearY - 1.5, borderTop: `3px dashed ${C.ink}` }} />
        <div style={{ position: 'absolute', left: 39, right: 30, top: tearY, bottom: 0, display: 'flex', flexDirection: 'column', justifyContent: 'center' }}>
          <span style={{ font: `19px/1.2 ${MONO}`, letterSpacing: '.11em', textTransform: 'uppercase' }}>{stubLabel}</span>
          <strong style={{ display: 'flex', alignItems: 'center', gap: '.2em', marginTop: '.18em', font: `400 55px/1 ${DISPLAY}`, letterSpacing: '-.065em' }}>
            {stubValue !== '—' ? <Icon name={stubIcon} style={{ width: '.86em', height: '.86em' }} sw={2.65} /> : null}{stubValue}
          </strong>
        </div>
      </div>
      {children}
    </div>
  );
};

export const Mast: React.FC = () => (
  <div style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 86, display: 'flex', alignItems: 'center', padding: `0 ${PAD}px`, borderBottom: `3px solid ${C.ink}`, background: C.white }}>
    <div style={{ display: 'flex', alignItems: 'center', gap: 13, font: `400 35.5px/1 ${DISPLAY}`, letterSpacing: '-.065em', whiteSpace: 'nowrap' }}>
      <span style={{ width: '1.28em', height: '1.28em', display: 'grid', placeItems: 'center', border: `2.5px solid ${C.ink}`, background: C.mint, boxShadow: `3px 3px ${C.ink}`, transform: 'rotate(-5deg)' }}>
        <Icon name="fingerprint" style={{ width: '.95em', height: '.95em' }} sw={2.2} />
      </span>
      Permission Slip
    </div>
    <span style={{ marginLeft: 'auto', display: 'flex', alignItems: 'center', gap: 9, font: `16.3px/1 ${MONO}` }}><Icon name="radio" />Recorded</span>
  </div>
);

export const Footer: React.FC = () => (
  <div style={{ position: 'absolute', left: 0, right: 0, bottom: 0, height: 66, display: 'flex', justifyContent: 'center', alignItems: 'center', gap: 11, borderTop: `3px solid ${C.ink}`, background: C.white, font: `15.7px/1.45 ${MONO}` }}>
    <span style={{ height: 12, width: 25, background: `repeating-linear-gradient(115deg,${C.ink} 0 3px,transparent 3px 6px)` }} />
    QNX 8.0 · QEMU · simulated arm (MuJoCo), bus &amp; button · scripted stand-in policy
  </div>
);

// A white console card (move-card style): head with icon + Archivo title + mono chip, body, technical line.
export const Card: React.FC<{ x: number; y: number; w: number; h: number; icon: string; title: string; chip?: string; tech?: React.ReactNode; techIcon?: string; children?: React.ReactNode; headBg?: string }> = ({ x, y, w, h, icon, title, chip, tech, techIcon = 'square-terminal', children, headBg = C.white }) => (
  <div style={{ position: 'absolute', left: x, top: y, width: w, height: h, display: 'flex', flexDirection: 'column', border: `3px solid ${C.ink}`, borderRadius: 3, background: C.white, boxShadow: `6px 6px 0 ${C.ink}`, overflow: 'hidden' }}>
    <div style={{ height: 56, flex: 'none', padding: '0 25px', display: 'flex', alignItems: 'center', justifyContent: 'space-between', borderBottom: `3px solid ${C.ink}`, background: headBg }}>
      <div style={{ display: 'flex', alignItems: 'center', gap: 9, font: `400 23px ${DISPLAY}`, letterSpacing: '-.045em' }}><Icon name={icon} sw={2.4} style={{ width: '1em', height: '1em' }} />{title}</div>
      {chip ? <span style={{ font: `16px ${MONO}` }}>{chip}</span> : null}
    </div>
    <div style={{ position: 'relative', flex: 1, minHeight: 0, overflow: 'hidden', background: C.camera }}>{children}</div>
    {tech !== undefined ? (
      <div style={{ flex: 'none', display: 'flex', alignItems: 'center', gap: 12, minHeight: 50, borderTop: `3px solid ${C.ink}`, padding: '8px 25px', font: `20px/1.3 ${MONO}`, background: C.white }}>
        <Icon name={techIcon} style={{ width: '1.12em', height: '1.12em' }} />{tech}
      </div>
    ) : null}
  </div>
);

export const Heading: React.FC<{ title: string; sub: string; y?: number }> = ({ title, sub, y = 128 }) => (
  <div style={{ position: 'absolute', left: PAD, top: y }}>
    <div style={{ font: `400 84px/.99 ${DISPLAY}`, letterSpacing: '-.07em' }}>{title}</div>
    <div style={{ marginTop: 12, fontSize: 24, fontWeight: 500, letterSpacing: '-.02em' }}>{sub}</div>
  </div>
);

// Whole-frame "press" (style.css :active, translate 3px with the shadow gone) and stamp-impact shake.
export const useShake = (hits: number[], amp = 6, frames = 4) => {
  const f = useCurrentFrame();
  for (const h of hits) {
    const d = f - h;
    if (d >= 0 && d < frames) {
      const k = (frames - d) / frames;
      return { x: Math.round(Math.sin(d * 2.7 + 1) * amp * k), y: Math.round(Math.cos(d * 3.1) * amp * k) };
    }
  }
  return { x: 0, y: 0 };
};

export const Still: React.FC<{ src: string; style?: React.CSSProperties }> = ({ src, style }) => (
  <Img src={staticFile(src)} style={{ position: 'absolute', inset: 0, width: '100%', height: '100%', objectFit: 'cover', ...style }} />
);

export const useT = () => {
  const f = useCurrentFrame(); const { fps } = useVideoConfig();
  return { f, t: f / fps, fps, F: (s: number) => Math.round(s * fps) };
};

export const Paper: React.FC<{ children?: React.ReactNode }> = ({ children }) => (
  <AbsoluteFill style={{ background: C.paper }} className="ps-root">{children}</AbsoluteFill>
);
