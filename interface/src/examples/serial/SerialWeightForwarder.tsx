import { FC, useContext, useMemo } from 'react';

import {
  Alert,
  Button,
  FormControl,
  FormControlLabel,
  InputLabel,
  MenuItem,
  Select,
  SelectChangeEvent,
  Switch,
  TextField,
} from '@mui/material';
import SaveIcon from '@mui/icons-material/Save';

import { SectionContent, FormLoader, ButtonRow, MessageBox } from '../../components';
import { FeaturesContext } from '../../contexts/features';
import { updateValue, useRest } from '../../utils';

import * as WfApi from './weightForwarderApi';
import { ForwardProtocol, WeightForwarderData } from './weightForwarderTypes';

const SerialWeightForwarder: FC = () => {
  const { features } = useContext(FeaturesContext);
  const { loadData, saveData, saving, setData, data, errorMessage } = useRest<WeightForwarderData>({
    read: WfApi.readWeightForwarder,
    update: WfApi.updateWeightForwarder,
  });

  const protocolOptions = useMemo(() => {
    const base: { value: ForwardProtocol; label: string }[] = [
      { value: 'off', label: 'Off' },
      { value: 'http', label: 'HTTP POST (JSON)' },
      { value: 'websocket', label: 'WebSocket client' },
    ];
    if (features?.mqtt) {
      base.push({ value: 'mqtt', label: 'MQTT publish' });
    }
    return base;
  }, [features?.mqtt]);

  const updateFormValue = updateValue(setData);

  const onProtocolChange = (e: SelectChangeEvent<string>) => {
    if (!data) {
      return;
    }
    setData({ ...data, forward_protocol: e.target.value as ForwardProtocol });
  };

  const content = () => {
    if (!data) {
      return <FormLoader onRetry={loadData} errorMessage={errorMessage} />;
    }

    const proto = (data.forward_protocol || 'off') as string;

    return (
      <>
        <MessageBox
          level="info"
          message={
            'When enabled, each new UART line is forwarded as JSON with a last_line field. ' +
            'The display unit can still subscribe to /ws/serial on this device.'
          }
          my={2}
        />

        <FormControlLabel
          control={
            <Switch
              name="forward_enabled"
              checked={!!data.forward_enabled}
              onChange={updateFormValue}
              color="primary"
              disabled={saving}
            />
          }
          label="Enable weight forwarder"
        />

        <FormControl fullWidth sx={{ mt: 2, mb: 2 }} disabled={saving}>
          <InputLabel id="wf-proto-label">Forward protocol</InputLabel>
          <Select
            labelId="wf-proto-label"
            label="Forward protocol"
            value={proto}
            onChange={onProtocolChange}
          >
            {protocolOptions.map((o) => (
              <MenuItem key={o.value} value={o.value}>
                {o.label}
              </MenuItem>
            ))}
          </Select>
        </FormControl>

        {proto === 'http' && (
          <TextField
            fullWidth
            label="HTTP URL"
            name="forward_http_url"
            value={data.forward_http_url || ''}
            onChange={updateFormValue}
            disabled={saving}
            helperText="http://host:port/path only (no https in firmware)"
            sx={{ mb: 2 }}
          />
        )}

        {proto === 'websocket' && (
          <>
            <TextField
              fullWidth
              label="WebSocket host"
              name="forward_ws_host"
              value={data.forward_ws_host || ''}
              onChange={updateFormValue}
              disabled={saving}
              sx={{ mb: 2 }}
            />
            <TextField
              fullWidth
              type="number"
              label="WebSocket port"
              name="forward_ws_port"
              value={data.forward_ws_port ?? 80}
              onChange={updateFormValue}
              disabled={saving}
              sx={{ mb: 2 }}
            />
            <TextField
              fullWidth
              label="WebSocket path"
              name="forward_ws_path"
              value={data.forward_ws_path || '/'}
              onChange={updateFormValue}
              disabled={saving}
              sx={{ mb: 2 }}
            />
            <FormControlLabel
              control={
                <Switch
                  name="forward_ws_ssl"
                  checked={!!data.forward_ws_ssl}
                  onChange={updateFormValue}
                  disabled={saving}
                />
              }
              label="Use TLS (wss)"
            />
          </>
        )}

        {proto === 'mqtt' && features?.mqtt && (
          <TextField
            fullWidth
            label="MQTT publish topic"
            name="forward_mqtt_topic"
            value={data.forward_mqtt_topic || ''}
            onChange={updateFormValue}
            disabled={saving}
            helperText="Requires MQTT broker connected in framework settings"
            sx={{ mb: 2 }}
          />
        )}

        <TextField
          fullWidth
          type="number"
          label="Minimum interval (ms)"
          name="forward_min_interval_ms"
          value={data.forward_min_interval_ms ?? 0}
          onChange={updateFormValue}
          disabled={saving}
          helperText="0 = no throttle between forwards"
          sx={{ mb: 2 }}
        />

        <Alert severity="info" sx={{ mb: 2 }}>
          Forwards OK: {data.forward_ok_count ?? 0}
          {data.forward_last_error ? ` — Last error: ${data.forward_last_error}` : ''}
        </Alert>

        <ButtonRow mt={1}>
          <Button startIcon={<SaveIcon />} disabled={saving} variant="contained" color="primary" onClick={saveData}>
            Save
          </Button>
        </ButtonRow>
      </>
    );
  };

  return (
    <SectionContent title="Weight forwarder" titleGutter>
      {content()}
    </SectionContent>
  );
};

export default SerialWeightForwarder;
