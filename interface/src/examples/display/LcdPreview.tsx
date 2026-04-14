import React, { FC } from 'react';
import { Box, Typography } from '@mui/material';

import { formatCentered16 } from './formatLcd';

export interface LcdPreviewProps {
  line1: string;
  line2: string;
  backlight: boolean;
}

/**
 * 16×2 character LCD-style preview (matches hardware). High contrast so it stays visible in light and dark themes.
 */
export const LcdPreview: FC<LcdPreviewProps> = ({ line1, line2, backlight }) => {
  const row1 = formatCentered16(line1);
  const row2 = formatCentered16(line2);
  const text = `${row1}\n${row2}`;

  return (
    <Box
      sx={{
        display: 'inline-block',
        border: '4px solid',
        borderColor: 'grey.700',
        borderRadius: 1,
        boxShadow: 2,
        bgcolor: backlight ? '#0a1f0a' : '#121212',
        color: backlight ? '#4ade80' : '#555',
        px: 2,
        py: 1.5,
      }}
    >
      <Typography
        component="pre"
        aria-label="LCD preview, 16 columns by 2 rows"
        sx={{
          m: 0,
          fontFamily: 'ui-monospace, "Cascadia Code", Menlo, Consolas, monospace',
          fontSize: { xs: '0.9rem', sm: '1.05rem' },
          lineHeight: 1.45,
          letterSpacing: '0.12em',
          whiteSpace: 'pre',
        }}
      >
        {text}
      </Typography>
    </Box>
  );
};

export default LcdPreview;
