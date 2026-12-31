import type { ReactNode } from 'react';
import clsx from 'clsx';
import Link from '@docusaurus/Link';
import useDocusaurusContext from '@docusaurus/useDocusaurusContext';
import Layout from '@theme/Layout';
import HomepageFeatures from '@site/src/components/HomepageFeatures';
import Heading from '@theme/Heading';

import styles from './index.module.css';

function HomepageHeader() {
  const { siteConfig } = useDocusaurusContext();
  return (
    <header className={clsx('hero', styles.heroBanner)}>
      <div className="container">
        {/* Decorative: the title below says the name already. */}
        <img src="img/logo.svg" alt="" className={styles.heroLogo} />
        <Heading as="h1" className="hero__title">
          {siteConfig.title}
        </Heading>
        <p className="hero__subtitle">{siteConfig.tagline}</p>
        <div className={styles.buttons}>
          <Link className="button button--primary button--lg" to="/docs/getting-started">
            Get started
          </Link>
          <Link className="button button--secondary button--lg" to="/docs/gallery">
            See the gallery
          </Link>
        </div>
        <div className={clsx('margin-top--lg', styles.heroScreenshot)}>
          <img
            src="img/hero.jpg"
            alt="Twelve worlds made by Ecumene, each a lit globe: living worlds, a red star's eyeball world, a desert, a dusty world, a moon, a sulphur moon, a lava world, an ice shell, and three giants, one with rings"
            className={styles.screenshotImage}
          />
        </div>
      </div>
    </header>
  );
}

export default function Home(): ReactNode {
  return (
    <Layout
      title="Planets for space games, grown from physics"
      description="Ecumene makes planets, moons and gas giants from a seed and a physical description, and bakes them into PBR maps any game engine can load.">
      <HomepageHeader />
      <main>
        <HomepageFeatures />
      </main>
    </Layout>
  );
}
