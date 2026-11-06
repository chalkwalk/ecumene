# Giant colours from measured spectra

`karkoschka1994_*.txt`: full-disc albedo spectra, 300-1000 nm (Karkoschka, E., 1994, Icarus 111,
174-192), as mirrored by NMSU's PDS Atmospheres node (https://atmos.nmsu.edu/planetary_datasets/).
Columns: vacuum and air wavelength (nm), methane absorption (1/km-am), full-disc albedo.

`eye.py jupiter saturn ...`: each world's colour as an eye adapted to sunlight sees it (CIE 1931
observer, Wyman-Sloan-Shirley fit; the Sun a 5778 K black body, von Kries to its white).
Jupiter's B-V excess over the Sun comes out 0.22, as published.

`tune.py [N] [--zones] [SCRATCH]`: rebakes the five test giants at 256 and fits
NATIVE_COLOURS in src/flow/giant.cpp so each map's area-mean chromaticity matches (N rounds,
default 3). It edits and rebuilds build-mounty; run it from the repository.
