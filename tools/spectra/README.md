# Giant colours from physics, checked against measured spectra

`karkoschka1994_*.txt`: full-disc albedo spectra, 300-1000 nm (Karkoschka, E., 1994, Icarus 111,
174-192), as mirrored by NMSU's PDS Atmospheres node (https://atmos.nmsu.edu/planetary_datasets/).
Columns: vacuum and air wavelength (nm), methane absorption (1/km-am), full-disc albedo.

`eye.py jupiter saturn ...`: each world's colour as an eye adapted to sunlight sees it (CIE 1931
observer, Wyman-Sloan-Shirley fit; the Sun a 5778 K black body, von Kries to its white).
Jupiter's B-V excess over the Sun comes out 0.22, as published.

`model.py`: the spectrum model src/flow/spectrum.cpp implements (its docstring has the physics):
haze mixed through the upper gas, a cloud-top chromophore, Rayleigh, methane and H2 collision-
induced absorption down to a Lambert cloud deck at its condensation level.
- `model.py fit` fits the free constants to Jupiter, Saturn, Uranus and Neptune (and Jupiter's
  belt-to-zone ratio from its images) and writes model_constants.txt;
- `model.py` shows each world's fit: deck pressure, methane, rms error, colours;
- `model.py cpp` writes src/flow/spectrum_data.inc (methane table and constants).
After a refit, update the prototype's numbers in tests/test_spectrum.cpp.

Residuals (2026-11-06): spectra 22-34% rms (methane band depths, mostly outside the eye's
range); colours as an eye sees them within ~10 sRGB levels; Saturn a little green, Uranus
a little dark.

All eight cloud families are now modelled in `src/flow/spectrum.cpp` (no lookup tables remain):
- `methane`, `ammonia`, `water`, `clear`: H2/He + CH4 + CIA + haze + chromophore.
- `hydrocarbon` (Titan): N2 + 3% CH4 + photochemical tholin haze fitted to `karkoschka1994_titan.txt`
  (`kh_th = 0.95`, `wh_th = 113.5 nm`, `tau_s = 4.89`; `p_V = 0.218` vs measured `0.222`).
- `sulfuric` (Venus): CO2 Rayleigh + thick conservative H2SO4 droplets + upper-cloud UV/blue
  absorber (< 500 nm, Pollack et al. 1980; `p_V ≈ 0.61`).
- `alkali` (Sudarsky Class IV): deep deck under P^2 pressure-broadened Na I (589 nm) & K I (768 nm)
  resonance wings (`p_V ≈ 0.03`, ultra-dark charcoal-indigo).
- `silicate` (Sudarsky Class V): high enstatite/forsterite/Fe mineral cloud deck (~0.18 bar) above
  thin gas where P^2 alkali wings vanish (`p_V ≈ 0.37`, warm ivory/bronze).
