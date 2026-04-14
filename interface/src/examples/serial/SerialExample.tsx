import React, { FC } from 'react';
import { Navigate, Route, Routes } from 'react-router-dom';

import { Tab } from '@mui/material';

import { RouterTabs, useRouterTab, useLayoutTitle } from '../../components';

import SerialExampleInfo from './SerialExampleInfo';
import SerialControlRest from './SerialControlRest';
import SerialControlWebSocket from './SerialControlWebSocket';
import SerialWeightForwarder from './SerialWeightForwarder';

const SerialExample: FC = () => {
  useLayoutTitle('Serial bridge');
  const { routerTab } = useRouterTab();

  return (
    <>
      <RouterTabs value={routerTab}>
        <Tab value="information" label="Information" />
        <Tab value="rest" label="REST" />
        <Tab value="socket" label="WebSocket" />
        <Tab value="forwarder" label="Weight forwarder" />
      </RouterTabs>
      <Routes>
        <Route path="information" element={<SerialExampleInfo />} />
        <Route path="rest" element={<SerialControlRest />} />
        <Route path="socket" element={<SerialControlWebSocket />} />
        <Route path="forwarder" element={<SerialWeightForwarder />} />
        <Route path="/*" element={<Navigate replace to="information" />} />
      </Routes>
    </>
  );
};

export default SerialExample;
