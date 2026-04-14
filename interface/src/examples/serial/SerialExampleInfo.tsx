import { FC } from 'react';

import { Typography, Box, List, ListItem, ListItemText, Alert } from '@mui/material';

import { SectionContent } from '../../components';

const SerialExampleInfo: FC = () => (
  <SectionContent title="Serial Bridge" titleGutter>
    <Alert severity="info" sx={{ mb: 2 }}>
      This firmware reads your scale (or other device) on UART and exposes the latest line on{' '}
      <code>/ws/serial</code> for the display unit. Connect the device TX to the ESP32 RX pin shown below (GND
      common).
    </Alert>

    <Typography variant="h6" gutterBottom>
      Wi-Fi
    </Typography>
    <Typography variant="body2" paragraph>
      Factory defaults join the <strong>Weighsoft</strong> 2.4&nbsp;GHz hotspot when no other STA settings are
      stored. Change Wi-Fi under the framework Wi-Fi settings after first connect if needed.
    </Typography>

    <Typography variant="h6" gutterBottom>
      Endpoints
    </Typography>
    <List dense>
      <ListItem>
        <ListItemText primary="REST" secondary="GET/POST /rest/serial — last_line, baud_rate" />
      </ListItem>
      <ListItem>
        <ListItemText primary="WebSocket" secondary="/ws/serial — same JSON as REST (live lines)" />
      </ListItem>
      <ListItem>
        <ListItemText
          primary="Weight forwarder"
          secondary="GET/POST /rest/weightForwarder — optional HTTP, WebSocket client, or MQTT publish on each UART line"
        />
      </ListItem>
    </List>

    <Box mt={2}>
      <Typography variant="body2" component="div">
        Backend: <code>src/examples/serial/</code>
      </Typography>
    </Box>
  </SectionContent>
);

export default SerialExampleInfo;
