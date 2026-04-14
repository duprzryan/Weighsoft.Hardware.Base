import React, { FC, useEffect, useState } from 'react';
import {
  Button,
  Checkbox,
  MenuItem,
  FormControlLabel,
  TextField,
  Box,
  Typography,
  Paper,
  Tab,
  Tabs,
  Alert,
} from '@mui/material';

import { SectionContent, FormLoader } from '../../components';
import { readDisplayData, updateDisplayData } from '../../api/display';
import { DisplayData, EMPTY_DISPLAY_DATA } from '../../types/display';
import { DISPLAY_SOCKET_PATH } from '../../api/endpoints';
import { useRest, useWs } from '../../utils';
import { LcdPreview } from './LcdPreview';

interface DisplayControlState {
  mode: 'rest' | 'websocket';
}

const DisplayControl: FC = () => {
  const [controlState, setControlState] = useState<DisplayControlState>({ mode: 'rest' });
  /** Local copy for WebSocket tab; synced from server until the user edits (then we avoid clobbering typing). */
  const [wsForm, setWsForm] = useState<DisplayData | null>(null);
  const [wsFormDirty, setWsFormDirty] = useState(false);

  const {
    loadData: loadRestData,
    saveData,
    data: restData,
    setData: setRestData,
    saving,
    errorMessage,
  } = useRest<DisplayData>({
    read: readDisplayData,
    update: updateDisplayData,
    fallbackData: EMPTY_DISPLAY_DATA,
  });

  const { connected: wsConnected, data: wsData, updateData: updateWsData } = useWs<DisplayData>(DISPLAY_SOCKET_PATH);

  useEffect(() => {
    if (controlState.mode === 'websocket') {
      setWsFormDirty(false);
      setWsForm({ ...(wsData ?? restData ?? EMPTY_DISPLAY_DATA) });
    } else {
      setWsForm(null);
      setWsFormDirty(false);
    }
    // Only when switching tabs: do not re-run on every server push or the form becomes read-only again.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [controlState.mode]);

  // Apply live device state (e.g. serial/WebSocket bridge weight) to the form when the user is not editing.
  useEffect(() => {
    if (controlState.mode !== 'websocket' || wsFormDirty || !wsData) {
      return;
    }
    setWsForm({ ...wsData });
  }, [controlState.mode, wsData, wsFormDirty]);

  const data =
    controlState.mode === 'rest'
      ? restData
      : (wsForm ?? restData ?? EMPTY_DISPLAY_DATA);

  if (!data) {
    return (
      <SectionContent title="Display Control" titleGutter>
        <FormLoader />
      </SectionContent>
    );
  }

  const updateField = (field: keyof DisplayData, value: string | number | boolean) => {
    if (controlState.mode === 'rest') {
      setRestData((prev) => (prev ? { ...prev, [field]: value } : prev));
      return;
    }
    setWsFormDirty(true);
    setWsForm((prev) => {
      const base = prev ?? restData ?? EMPTY_DISPLAY_DATA;
      const next = { ...base, [field]: value };
      updateWsData(next);
      return next;
    });
  };

  const handleModeChange = (event: React.SyntheticEvent, newMode: 'rest' | 'websocket') => {
    setControlState({ mode: newMode });
    if (newMode === 'rest' && !restData) {
      loadRestData();
    }
  };

  const handleSave = async () => {
    if (controlState.mode === 'rest') {
      await saveData();
    }
  };

  const line1Length = data.line1?.length || 0;
  const line2Length = data.line2?.length || 0;

  const rawPreview1 = data.line1 ?? '';
  const rawPreview2 = data.line2 ?? '';
  const previewBothEmpty = rawPreview1.length === 0 && rawPreview2.length === 0;
  const previewLine1 = previewBothEmpty ? EMPTY_DISPLAY_DATA.line1 : rawPreview1;
  const previewLine2 = previewBothEmpty ? EMPTY_DISPLAY_DATA.line2 : rawPreview2;

  return (
    <SectionContent title="Display Control" titleGutter>
      <Alert severity="info" sx={{ mb: 2 }}>
        Control the LCD display using REST (manual save) or WebSocket (real-time updates).
      </Alert>

      <Tabs value={controlState.mode} onChange={handleModeChange} sx={{ mb: 2 }}>
        <Tab label="REST Mode" value="rest" />
        <Tab label="WebSocket Mode" value="websocket" />
      </Tabs>

      <TextField
        label="Line 1"
        fullWidth
        variant="outlined"
        value={data.line1 || ''}
        onChange={(e) => updateField('line1', e.target.value)}
        helperText={`${line1Length}/48 characters${line1Length > 48 ? ' (will be truncated)' : ''}`}
        sx={{ mb: 2 }}
      />

      <TextField
        label="Line 2"
        fullWidth
        variant="outlined"
        value={data.line2 || ''}
        onChange={(e) => updateField('line2', e.target.value)}
        helperText={`${line2Length}/48 characters${line2Length > 48 ? ' (will be truncated)' : ''}`}
        sx={{ mb: 2 }}
      />

      <TextField
        label="I2C Address"
        fullWidth
        select
        variant="outlined"
        value={data.i2c_address || 0x27}
        onChange={(e) => updateField('i2c_address', parseInt(e.target.value))}
        helperText="Change if your display uses a different I2C address"
        sx={{ mb: 2 }}
      >
        <MenuItem value={0x27}>0x27 (default)</MenuItem>
        <MenuItem value={0x3F}>0x3F (alternative)</MenuItem>
      </TextField>

      <FormControlLabel
        control={
          <Checkbox
            checked={Boolean(data.pcf8574_alt_layout)}
            onChange={(e) => updateField('pcf8574_alt_layout', e.target.checked)}
          />
        }
        label="PCF8574 alternate pinout (QAPASS / generic I2C backpacks)"
        sx={{ mb: 2 }}
      />
      <Typography variant="caption" color="text.secondary" display="block" sx={{ mb: 2, mt: -1 }}>
        If the LCD shows two full rows of blocks but I2C scan finds 0x27/0x3F, try toggling this, save, and power-cycle once.
      </Typography>

      <FormControlLabel
        control={
          <Checkbox
            checked={data.backlight}
            onChange={(e) => updateField('backlight', e.target.checked)}
          />
        }
        label="Backlight"
        sx={{ mb: 2 }}
      />

      <FormControlLabel
        control={
          <Checkbox
            checked={Boolean(data.backlight_active_low)}
            onChange={(e) => updateField('backlight_active_low', e.target.checked)}
          />
        }
        label="I2C backpack: backlight active-low (blue LED)"
        sx={{ mb: 1 }}
      />
      <Typography variant="caption" color="text.secondary" display="block" sx={{ mb: 2, mt: -0.5 }}>
        Turn on if the LCD works but the blue backlight never lights (common on QAPASS-style boards). Save, then toggle
        Backlight off/on once. Also check the LED jumper on the backpack is fitted.
      </Typography>

      <Paper elevation={2} sx={{ p: 2, mb: 2, bgcolor: 'background.default' }}>
        <Typography variant="subtitle2" gutterBottom color="text.primary">
          Display preview (16×2 characters)
        </Typography>
        <Typography variant="caption" color="text.secondary" display="block" sx={{ mb: 1 }}>
          Same layout as the device: each line trimmed, truncated to 16 characters, then centered.
        </Typography>
        <LcdPreview line1={previewLine1} line2={previewLine2} backlight={Boolean(data.backlight)} />
      </Paper>

      {controlState.mode === 'rest' && (
        <Button
          variant="contained"
          color="primary"
          onClick={handleSave}
          disabled={saving}
        >
          {saving ? 'Saving...' : 'Save'}
        </Button>
      )}

      {controlState.mode === 'websocket' && (
        <Alert severity={wsConnected ? 'success' : 'info'} sx={{ mt: 2 }}>
          {wsConnected
            ? 'Changes are sent in real-time via WebSocket.'
            : 'Connecting to WebSocket… Preview shows the last REST load until the link is ready.'}
        </Alert>
      )}

      {errorMessage && (
        <Box sx={{ color: 'error.main', mt: 2 }}>{errorMessage}</Box>
      )}
    </SectionContent>
  );
};

export default DisplayControl;
