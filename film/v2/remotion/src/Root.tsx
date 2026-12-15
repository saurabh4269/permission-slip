import React from 'react';
import { Composition } from 'remotion';
import { PermissionSlip, FPS } from './ps/PermissionSlip';
import { END } from './ps/cues';

export const RemotionRoot: React.FC = () => (
  <Composition id="PermissionSlip" component={PermissionSlip} durationInFrames={Math.round(END * FPS)} fps={FPS} width={1920} height={1080} />
);
