import { FC } from 'react';

import { List } from '@mui/material';
import DisplaySettingsIcon from '@mui/icons-material/DisplaySettings';

import { PROJECT_PATH } from '../api/env';
import LayoutMenuItem from '../components/layout/LayoutMenuItem';

const ProjectMenu: FC = () => (
  <List>
    <LayoutMenuItem icon={DisplaySettingsIcon} label="Display" to={`/${PROJECT_PATH}/display`} />
  </List>
);

export default ProjectMenu;
