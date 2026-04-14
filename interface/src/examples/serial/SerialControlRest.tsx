import { FC } from 'react';

import { Button, TextField } from '@mui/material';
import SaveIcon from '@mui/icons-material/Save';

import { SectionContent, FormLoader, ButtonRow, MessageBox } from '../../components';
import { updateValue, useRest } from '../../utils';

import * as SerialApi from './api';
import { SerialState } from './types';

const SerialControlRest: FC = () => {
  const { loadData, saveData, saving, setData, data, errorMessage } = useRest<SerialState>({
    read: SerialApi.readSerialState,
    update: SerialApi.updateSerialState,
  });

  const updateFormValue = updateValue(setData);

  const content = () => {
    if (!data) {
      return <FormLoader onRetry={loadData} errorMessage={errorMessage} />;
    }

    return (
      <>
        <MessageBox
          level="info"
          message="Set UART baud to match your scale. Last line is read-only here (updated from the scale)."
          my={2}
        />
        <TextField
          name="baud_rate"
          label="Baud rate"
          type="number"
          fullWidth
          disabled={saving}
          value={data.baud_rate}
          onChange={updateFormValue}
          sx={{ mb: 2 }}
        />
        <TextField label="Last line (read-only)" fullWidth disabled multiline minRows={2} value={data.last_line || ''} />
        <ButtonRow mt={2}>
          <Button startIcon={<SaveIcon />} disabled={saving} variant="contained" color="primary" onClick={saveData}>
            Save
          </Button>
        </ButtonRow>
      </>
    );
  };

  return (
    <SectionContent title="REST — UART settings" titleGutter>
      {content()}
    </SectionContent>
  );
};

export default SerialControlRest;
