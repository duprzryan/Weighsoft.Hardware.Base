import { AxiosPromise } from 'axios';

import { AXIOS } from '../../api/endpoints';
import { WeightForwarderData } from './weightForwarderTypes';

export function readWeightForwarder(): AxiosPromise<WeightForwarderData> {
  return AXIOS.get('/weightForwarder');
}

export function updateWeightForwarder(data: WeightForwarderData): AxiosPromise<WeightForwarderData> {
  return AXIOS.post('/weightForwarder', data);
}
