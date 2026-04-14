import { FC } from 'react';

import { TextField } from '@mui/material';

import { WEB_SOCKET_ROOT } from '../../api/endpoints';
import { FormLoader, MessageBox, SectionContent } from '../../components';
import { useWs } from '../../utils';

import { SerialState } from './types';

export const SERIAL_WEBSOCKET_URL = WEB_SOCKET_ROOT + 'serial';

const SerialControlWebSocket: FC = () => {
  const { connected, data } = useWs<SerialState>(SERIAL_WEBSOCKET_URL);

  const content = () => {
    if (!connected || !data) {
      return <FormLoader message="Connecting to WebSocket…" />;
    }

    return (
      <>
        <MessageBox
          level="info"
          message="Live JSON from the serial service. Weight lines appear in last_line as they arrive from UART."
          my={2}
        />
        <TextField label="Baud rate" fullWidth disabled value={data.baud_rate} sx={{ mb: 2 }} />
        <TextField label="Last line" fullWidth disabled multiline minRows={3} value={data.last_line || ''} />
      </>
    );
  };

  return (
    <SectionContent title="WebSocket — live stream" titleGutter>
      {content()}
    </SectionContent>
  );
};

export default SerialControlWebSocket;
