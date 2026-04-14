import { AxiosPromise } from 'axios';

import { AXIOS } from '../../api/endpoints';
import { SerialState } from './types';

export function readSerialState(): AxiosPromise<SerialState> {
  return AXIOS.get('/serial');
}

export function updateSerialState(serialState: SerialState): AxiosPromise<SerialState> {
  return AXIOS.post('/serial', serialState);
}
