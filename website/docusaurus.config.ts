import { themes as prismThemes } from 'prism-react-renderer';
import type { Config } from '@docusaurus/types';
import type * as Preset from '@docusaurus/preset-classic';

const config: Config = {
  title: 'Ecumene',
  tagline: 'Worlds for space games, grown from physics and baked into maps',
  favicon: 'img/favicon.ico',

  future: {
    v4: true,
  },

  url: 'https://ecumene.chalkwalkmusic.com',
  baseUrl: '/',

  organizationName: 'chalkwalk',
  projectName: 'ecumene',

  onBrokenLinks: 'throw',

  // Plain Markdown, not MDX: the same pages are copied to the wiki.
  markdown: { format: 'detect' },

  i18n: {
    defaultLocale: 'en',
    locales: ['en'],
  },

  presets: [
    [
      'classic',
      {
        docs: {
          sidebarPath: './sidebars.ts',
          routeBasePath: 'docs',
          editUrl: 'https://github.com/chalkwalk/ecumene/tree/main/website/',
        },
        blog: false,
        theme: {
          customCss: './src/css/custom.css',
        },
      } satisfies Preset.Options,
    ],
  ],

  themeConfig: {
    image: 'img/social-card.jpg',
    colorMode: {
      respectPrefersColorScheme: true,
    },
    navbar: {
      title: 'Ecumene',
      // Decorative: the title beside it already carries the name, so an alt
      // text here would only make a screen reader say "Ecumene" twice.
      logo: {
        alt: '',
        src: 'img/logo.png',
      },
      items: [
        {
          type: 'docSidebar',
          sidebarId: 'docsSidebar',
          position: 'left',
          label: 'Manual',
        },
        {
          href: 'https://github.com/chalkwalk/ecumene',
          label: 'GitHub',
          position: 'right',
        },
      ],
    },
    footer: {
      style: 'dark',
      links: [
        {
          title: 'Manual',
          items: [
            { label: 'Getting started', to: '/docs/getting-started' },
            { label: 'Making a world', to: '/docs/worlds' },
            { label: 'The maps', to: '/docs/maps' },
            { label: 'In an engine', to: '/docs/engines' },
            { label: 'Gallery', to: '/docs/gallery' },
          ],
        },
        {
          title: 'Project',
          items: [
            { label: 'GitHub', href: 'https://github.com/chalkwalk/ecumene' },
            {
              label: 'Contributing',
              href: 'https://github.com/chalkwalk/ecumene/blob/main/CONTRIBUTING.md',
            },
            {
              label: 'Principles',
              href: 'https://github.com/chalkwalk/ecumene/blob/main/PRINCIPLES.md',
            },
          ],
        },
      ],
      copyright: `Ecumene is free software under the GPLv3. Copyright &copy; ${new Date().getFullYear()} ChalkWalk.`,
    },
    prism: {
      theme: prismThemes.github,
      darkTheme: prismThemes.dracula,
      additionalLanguages: ['bash', 'cmake', 'toml'],
    },
  } satisfies Preset.ThemeConfig,
};

export default config;
