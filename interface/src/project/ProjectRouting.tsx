import { FC } from 'react';
import { Navigate, Routes, Route } from 'react-router-dom';

import Display from '../examples/display/Display';

const ProjectRouting: FC = () => {
  return (
    <Routes>
      <Route path="display/*" element={<Display />} />
      <Route path="*" element={<Navigate to="display/information" replace />} />
    </Routes>
  );
};

export default ProjectRouting;
