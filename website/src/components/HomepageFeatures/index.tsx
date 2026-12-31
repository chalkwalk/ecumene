import type { ReactNode } from 'react';
import clsx from 'clsx';
import Heading from '@theme/Heading';
import styles from './styles.module.css';

type FeatureItem = {
  title: string;
  description: ReactNode;
};

const FeatureList: FeatureItem[] = [
  {
    title: 'A world from a seed',
    description: <>One command draws a whole world: its star, its size and what it is made of, then what follows from those. The same file makes the same world again.</>,
  },
  {
    title: 'Described, not painted',
    description: <>You say how big, how warm, how wet and how old. Plates, rivers, craters, climate, clouds and a giant&rsquo;s bands grow from that, so what you see has a reason to be there.</>,
  },
  {
    title: 'Every kind of round world',
    description: <>Airless and icy moons, dusty deserts, living worlds, snowballs, lava worlds, worlds locked to a red star, and gas giants with rings, all through one program.</>,
  },
  {
    title: 'Maps an engine can load',
    description: <>Colour, normal, height, occlusion, roughness and metal, glow, clouds, clear coat and close-up detail tiles, as cube faces or flat maps, or the whole planet as one .glb file.</>,
  },
];

function Feature({ title, description }: FeatureItem) {
  return (
    <div className={clsx('col col--6')}>
      <div className={styles.feature}>
        <Heading as="h3">{title}</Heading>
        <p>{description}</p>
      </div>
    </div>
  );
}

export default function HomepageFeatures(): ReactNode {
  return (
    <section className={styles.features}>
      <div className="container">
        <div className="row">
          {FeatureList.map((props, idx) => (
            <Feature key={idx} {...props} />
          ))}
        </div>
      </div>
    </section>
  );
}
