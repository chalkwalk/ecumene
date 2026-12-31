# Sources

Data and papers Ecumene's models and measures are anchored to (`DESIGN.md §6.7`).

## Elevation

- **ETOPO 2022**, 60 arc-second surface elevation (ice surface), NOAA National Centers
  for Environmental Information, 2022. doi:10.25921/fd45-gt74. Public domain. Used by
  `tools/terrain.py` as the reference for terrain structure (`docs/terrain-measure.md`).
  Fetched as a 5 arc-minute stride through NOAA's OPeNDAP service:

      https://www.ngdc.noaa.gov/thredds/dodsC/global/ETOPO2022/60s/60s_surface_elev_netcdf/ETOPO_2022_v1_60s_N90W180_surface.nc.dods?z[0:5:10799][0:5:21599],lat[0:5:10799]

  (brackets URL-encoded), saved to `out/reference/etopo2022_5min.dods` (not in git).
- **World elevation map, 8-bit** (Wikimedia Commons, "World Elevation Map 8 bit (World
  Height map) (alternative version)"): used only for close-up visual crops beside our
  height maps. Its 8-bit steps make it unfit for measurement.

## Landscape evolution

- Braun, J. and Willett, S. D. (2013). A very efficient O(n), implicit and parallel method
  to solve the stream power equation governing fluvial incision and landscape evolution.
  *Geomorphology* 180-181, 170-179.
- Yuan, X. P., Braun, J., Guerit, L., Rouby, D. and Cordonnier, G. (2019). A new efficient
  method to solve the stream power law model taking into account sediment deposition.
  *JGR Earth Surface* 124, 1346-1365.
- Cordonnier, G., Bovy, B. and Braun, J. (2019). A versatile, linear complexity algorithm
  for flow routing in topographies with depressions. *Earth Surface Dynamics* 7, 549-562.
- Cordonnier, G., Braun, J., Cani, M.-P., Benes, B., Galin, E., Peytavie, A. and Guérin, E.
  (2016). Large scale terrain generation from tectonic uplift and fluvial erosion.
  *Computer Graphics Forum* 35(2).

## Air

What `src/core/air.cpp` and `src/core/conditions.cpp` are anchored to. Read as abstracts
and summaries, not in full, except where a figure is given.

- Goldblatt, C. et al. (2009). Nitrogen-enhanced greenhouse warming on early Earth.
  *Nature Geoscience* 2, 891-896. Twice the nitrogen: +4.4 K.
- Pierrehumbert, R. and Gaidos, E. (2011). Hydrogen greenhouse planets beyond the
  habitable zone. *ApJ Letters* 734, L13. 40 bar of hydrogen keeps a three-Earth-mass
  planet above freezing; 10 AU from a G star is from a later paper (arXiv:1807.09504).
- Goldblatt, C., Robinson, T., Zahnle, K. and Crisp, D. (2013). Low simulated radiation
  limit for runaway greenhouse climates. *Nature Geoscience* 6, 661-667. Steam's limit,
  282 W/m2.
- Kreidberg, L. et al. (2019). Absence of a thick atmosphere on the terrestrial exoplanet
  LHS 3844b. *Nature* 573, 87-90. A bare locked world: day side 1040 K, night near none.
- Carbon dioxide's vapour pressure: NIST WebBook (Giauque and Egan 1937); its heat of
  sublimation at low temperature, *Monatshefte fur Chemie* 136, 2017-2027 (2005),
  arXiv:1403.4403.
- Fray, N. and Schmitt, B. (2009). Sublimation of ices of astrophysical interest.
  *Planetary and Space Science* 57, 2053-2080. Not used yet: where to check the other
  gases' sublimation.
- Ammonia in water (`brine_freezes_k`, `brine_boils_k`): the eutectic, 176 K, as given in search
  summaries of recent heat-capacity work; 25 % freezing at -57.5 C and boiling at 37.7 C
  (webqc.org, no primary source found); 34 % dissolving at 20 C (OSHA). The curves through them are
  ours. To check against: Leliwa-Kopystynski, J. et al. (2002), *Icarus* 159, 518-528 (its liquidus).
- Lopez, E. and Fortney, J. (2014). Understanding the mass-radius relation for
  sub-Neptunes. *ApJ* 792, 1 (arXiv:1311.0329). Its equation 3, read in the preprint: an
  envelope's thickness by mass, share, light and age (1 to 20 Earths; rough, ~0.1 dex).
- Fulton, B. et al. (2017), arXiv:1703.10375. The gap in planet sizes near 1.8 Earth radii.
- The Moon's colour index, B-V 0.92 (Sun 0.65): the table in Wikipedia's "Color index".
  Sets how far space weathering reddens airless rock (rock_surface.comp); how it grows with
  iron and sunlight is ours.
- Abe, Y., Abe-Ouchi, A., Sleep, N. H. and Zahnle, K. J. (2011). Habitable zone limits for
  dry planets. *Astrobiology* 11(5), 443-460. A land planet freezes over at 77 % of the
  Sun's light, a sea planet at 90 %: less water for cloud, snow and ice. Read as a summary:
  the sea share the snow and cloud fade below (climate.cpp) is ours.
- Lorenz, R. et al. (1997). Seasonal change on Titan observed with the Hubble Space Telescope
  WFPC-2; Lorenz, R. et al. (2004) on its narrow bands. Titan's halves 15% apart at 439 nm in
  1994, 6% in 1997, about level at 619 nm. Read as summaries: how the contrast goes with tilt
  and the year's length (`haze_season`) is ours.
- Sullivan, R. et al. (1998). Episodic plate separation and fracture infill on the surface of
  Europa; Tufts, B. et al. (2000). Lithospheric dilation on Europa. Wedge-shaped bands, filled
  as fractures widened. Read as summaries: a third of the cracks as wedges is ours.
- Cahoy, K., Marley, M. and Fortney, J. (2010). Exoplanet albedo spectra and colors as a
  function of planet phase, separation, and metallicity (arXiv:1009.3071); Gao, P. et al.
  (2017). Sulfur hazes in giant exoplanet atmospheres (arXiv:1701.00318). Giants warmer than
  Jupiter span many colours and their hazes are uncertain. Read as summaries: that the seed
  draws how brown (`giant_description`) is ours.
- Kodama, T. et al. (2018). Dependence of the onset of the runaway greenhouse effect on the
  latitudinal surface water distribution of Earth-like planets (arXiv:1801.07202). Seas run
  away at about 1.3 Suns on a sea world, 1.8 on the driest. Read as a summary: what water
  counts as which (`runaway_insolation`, air.cpp) is ours.
- Yang, J. et al. (2014). Strong dependence of the inner edge of the habitable zone on
  planetary rotation rate (arXiv:1404.4992). Slow spinners are shaded by their noon clouds.
  Read as a summary: the factor, 1.6 at two months a turn, is ours.
- Cahalan, R. F. and Snider, J. B. (1989). Marine stratocumulus structure. *Remote Sensing of
  Environment* 28, 95-107. Liquid water's spectrum falls as k^-5/3, unbroken to 100 km; Landsat's
  brightness likewise down to ~200 m, then as k^-3. Read as a summary (ntrs.nasa.gov/citations/19900028054).
- Smith, B. A. et al. (1989). Voyager 2 at Neptune: imaging science results. *Science* 246,
  1422-1449. White methane clouds over a deeper deck; JPL's caption to PIA00058 gives their streaks
  50 to 200 km wide, along the latitudes, some 50 km up. Read as captions and a summary: the
  share they cover and their belts in look.cpp are ours.
- Turbet, M. et al. (2021). Day-night cloud asymmetry prevents early oceans on Venus but not
  on Earth. *Nature* 598, 276-280 (arXiv:2110.08801). Under steam, cloud gathers on the
  night side and the day side clears. Read as a summary.
- Chaverot, G. et al. (2023). First exploration of the runaway greenhouse transition with a
  GCM (arXiv:2309.05449). A bar of steam already carries a thick deck of cloud, mostly by
  night. Read as a summary: the cloud's depth in derive.cpp is ours.
- Bird, R. E. and Riordan, C. (1986), SPECTRL2, its table read in pvlib's source
  (`pvlib/spectrum/spectrl2.py`). Water vapour's absorption at 593, 690 to 710 and 718 to
  740 nm (`steam_per_cm`, spectrum.cpp). It has none between, being made for Earth's sky: the
  weak bands and wings there are our rounded guesses, and they set how blue deep steam is.
- Boukrouche, R., Lichtenberg, T. and Pierrehumbert, R. (2021). Beyond runaway: initiation
  of the post-runaway greenhouse state on rocky exoplanets. *ApJ* 919, 130
  (arXiv:2107.14150). Hot ground under steam radiates through the air's windows; past
  ~2000 K in the visible. Read as a summary: the ceiling's numbers in air.cpp are ours.
- Parmentier, V., Showman, A. P. and Fortney, J. J. (2020). The cloudy shape of hot Jupiter
  thermal phase curves (arXiv:2010.06934). Strong day-night contrast, a hot spot east of
  noon, cloudy nights. Read as a summary: the strengths and angles in derive.cpp, giant.cpp
  and bake.cpp are ours.
- Morley, C. V. et al. (2012). Neglected clouds in T and Y dwarf atmospheres. *ApJ* 756, 172
  (arXiv:1206.4313). Na2S, KCl, ZnS and other clouds from 400 to 1300 K. Read as a summary:
  spectrum.cpp's temperatures, colour and shares for a clear giant's salts are ours.
- Pierrehumbert, R. T., Brogniez, H. and Roca, R. (2007). On the relative humidity of the
  atmosphere, in *The Global Circulation of the Atmosphere* (Princeton). Vapour carried by the
  wind through a field of saturation, the excess condensing: `shaders/weather_step.comp`. Read
  as a summary: the times and strengths of moistening, sinking, convection and rain are ours.
- **Sunlight sent back, ice by the year's mean, heat spread and stored** (`src/rock/climate.cpp`):
  Biasiotti, L. et al. (2022), EOS-ESTM: a flexible climate model for habitable exoplanets,
  *MNRAS* 514, 5105 (arXiv:2206.05151, https://arxiv.org/abs/2206.05151): Eqs. 2-6 and 11-13,
  Tables 3, 4, 7 and 9. Read by section through a summary; its section 3.1.5 on was not. Its
  outgoing heat (a radiative model) and spin rule are not used; nor its rule for sea ice (the sea freezes at 271.35 K here; the few degrees to
  all ice, and EXCHANGE, are ours).
- **Plants' cover by rain** (`shaders/rock_surface.comp`): Sankaran, M. et al. (2005), Determinants of
  woody cover in African savannas, *Nature* 438, 846 (https://doi.org/10.1038/nature04070), its abstract:
  the most woody cover rises linearly with rain to ~650 mm a year. Used for all plants; the dry end
  (~100 mm) and the square on the rain's pattern are ours.
- **Earth's plates, for a test** (`out/reference/pb2002/`, not kept in the repository): Bird, P. (2003), An
  updated digital model of plate boundaries, *G-cubed* 4(3), 1027 (doi:10.1029/2001GC000252). Outlines as
  converted by Hugo Ahlenius, Nordpil (https://github.com/fraxen/tectonicplates, ODC-BY 1.0); poles from
  Bird's own `PB2002_poles.dat` (no licence stated there).
- **Measured Earth, for tests** (`out/reference/`, not kept in the repository): NCEP Reanalysis 2 m air
  and sunlight at the top of the air, GPCP rain and OISST sea ice, months' means 1991-2020, from NOAA PSL
  (https://psl.noaa.gov, files under https://downloads.psl.noaa.gov/Datasets/). `tests/test_climate.cpp`
  holds its temperatures by latitude.
- **Rain against the column's humidity**: Bretherton, Peters and Back 2004, J. Climate 17,
  P = exp[11.4 (r - 0.522)] mm/day over the tropical oceans
  (https://www.aos.wisc.edu/~lback/wvpprecip.pdf); used by `run_rain_map`.
- **Currents and the air's planetary waves** (`sea_currents`, `turning_flow`, src/rock/climate.cpp):
  Stommel 1948's wind-driven gyre; Gill 1980's damped response to heating. From memory, not re-read.

- Rosenburg, M. A., et al. (2011), Global surface slopes and roughness of the Moon from LOLA, JGR 116, E02001; and its
  map MAS_560M_16 (http://imbrium.mit.edu/EXTRAS/FRACTAL/), median slope along the track over 560 m, measured here
  2026-12-28: the whole Moon 3.4 degrees, far-side highlands (150-230 E, 0-60 N) 4.5, Imbrium 0.3, Tranquillitatis 0.6.
  Hurst exponent 0.95 in the highlands, 0.76 in the maria (`shaders/rock_worn.comp`, `tests/test_look.cpp` slopes).
- Cox, C. and Munk, W. (1954), the sea's slopes from sun glitter: mean square 0.003 + 0.00512 U (`sea_roughness`, rocky.cpp).
- Keating, D., Cowan, N. and Dang, L. (2019). Uniformly hot nightside temperatures on
  short-period gas giants; Gao, P. and Powell, D. (2021). A universal cloud composition on the
  nightsides of hot Jupiters (arXiv:2107.06417). Cloud tops near 1100 K, whatever the planet.
  Read as summaries: how thick the cloud is and where it parts are ours.
- Sromovsky, L. et al. (2017). A possibly universal red chromophore for modeling color
  variations on Jupiter (arXiv:1706.02779). A thin stain over the cloud, made of ammonia by
  sunlight. Read as a summary: that belts over water cloud have three quarters as much is ours.
- Dadic, R. et al. (2013). Effects of bubbles, cracks, and volcanic tephra on the spectral
  albedo of bare ice near the Transantarctic Mountains: implications for sea glaciers on
  Snowball Earth. Snow 0.80 and bare blue ice 0.57 under a clear sky. Read as a summary: how
  much of the sea is bare, and its cracks and ridges, are ours.
- Mars wind streaks against the heights of what casts them (NTRS 19840015418). Read as a
  summary: that small obstacles cast relatively longer tails; the lengths here are ours.
- NASA Blue Marble cloud map (public domain; read from a 1024 x 512 copy shipped with three.js): the
  share of cloud's variation at each size, tropics and storm belts. It misses low, thin cloud.
