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
