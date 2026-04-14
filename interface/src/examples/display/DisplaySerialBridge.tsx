import { FC, useEffect } from 'react';
import {
  TextField,
  Select,
  MenuItem,
  FormControl,
  InputLabel,
  Button,
  Alert,
  Box,
  Typography,
  Paper
} from '@mui/material';
import { SectionContent, FormLoader } from '../../components';
import { useRest } from '../../utils';
import { readDisplayData, updateDisplayData } from '../../api/display';
import { DisplayData } from '../../types/display';

export const DisplaySerialBridge: FC = () => {
  const { loadData, saveData, saving, data, setData } = useRest<DisplayData>({
    read: readDisplayData,
    update: updateDisplayData
  });

  useEffect(() => {
    loadData();
  }, [loadData]);

  if (!data) {
    return <FormLoader />;
  }

  const handleModeChange = (mode: 'off' | 'websocket') => {
    setData({ ...data, bridge_mode: mode });
  };

  return (
    <SectionContent title="Serial Bridge">
      <Alert severity="info" sx={{ mb: 2 }}>
        Connect this display to the Serial ESP and show live weight data on the LCD.
      </Alert>

      <FormControl fullWidth sx={{ mb: 2 }}>
        <InputLabel>Bridge Mode</InputLabel>
        <Select
          value={data.bridge_mode}
          label="Bridge Mode"
          onChange={(e) => handleModeChange(e.target.value as any)}
        >
          <MenuItem value="off">Off (Disabled)</MenuItem>
          <MenuItem value="websocket">WebSocket (Serial ESP)</MenuItem>
        </Select>
      </FormControl>

      {data.bridge_mode === 'websocket' && (
        <Paper elevation={1} sx={{ p: 2, mb: 2, bgcolor: 'background.paper' }}>
          <Typography variant="subtitle2" gutterBottom color="text.primary">
            WebSocket Configuration
          </Typography>
          <TextField
            fullWidth
            label="Serial Device IP"
            value={data.serial_device_ip}
            onChange={(e) => setData({ ...data, serial_device_ip: e.target.value })}
            helperText="e.g. 192.168.3.100 (Serial ESP hotspot client IP)"
            sx={{ mb: 2 }}
          />
          <TextField
            fullWidth
            type="number"
            label="Port"
            value={data.serial_device_port}
            onChange={(e) => setData({ ...data, serial_device_port: parseInt(e.target.value) || 80 })}
            helperText="Usually 80"
            sx={{ mb: 2 }}
          />
          <TextField
            fullWidth
            label="Serial WebSocket path"
            value={data.serial_ws_path || '/ws/serial'}
            onChange={(e) => setData({ ...data, serial_ws_path: e.target.value })}
            helperText="Must match Serial ESP WebSocket path (default: /ws/serial)"
          />
        </Paper>
      )}

      <Box sx={{ mt: 3 }}>
        <Button
          variant="contained"
          color="primary"
          onClick={saveData}
          disabled={saving || data.bridge_mode === 'off'}
        >
          {data.bridge_mode === 'off' ? 'Select Mode to Enable' : 'Save Bridge Settings'}
        </Button>
      </Box>
    </SectionContent>
  );
};
