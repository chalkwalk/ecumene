import type { SidebarsConfig } from '@docusaurus/plugin-content-docs';

const sidebars: SidebarsConfig = {
  docsSidebar: [
    'intro',
    'getting-started',
    {
      type: 'category',
      label: 'Using Ecumene',
      collapsed: false,
      items: ['worlds', 'maps', 'engines'],
    },
    'gallery',
    'developers',
  ],
};

export default sidebars;
