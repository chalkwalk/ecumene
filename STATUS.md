# Ecumene — Session Status & Handover

**Date:** 2026-11-22  
**Ecumene (`main`):** `6cf880f` (local commits only; nothing pushed)  
**SNIS `pbr-lab` (`/home/programming/space-nerds-in-space/.claude/worktrees/pbr-lab`, branch `pbr-lab`):** `90ecc5d6` (local commits only; nothing pushed)

---

## 1. Quick Start (Build, Test, Render)

```bash
# Build Ecumene (always use build-mounty/ and <= 4 jobs; disable ccache in sandbox)
CCACHE_DISABLE=1 cmake --build build-mounty -j4
ctest --test-dir build-mounty --output-on-failure

# Validate & regenerate parameter docs after editing src/core/params.cpp
build-mounty/ecumene params --markdown > docs/parameters.md
build-mounty/ecumene check worlds/catalogue/ringed_ocean.toml

# Bake for SNIS pbr_lab
build-mounty/ecumene bake worlds/rocky/earth.toml --size 512 --snis -o out/earth

# Build SNIS pbr_lab
make -C /home/programming/space-nerds-in-space/.claude/worktrees/pbr-lab/labs -j4 bin/pbr_lab-pbr

# Render a 360° planet-spin / 180° camera counter-orbit turntable starting on the terminator
cd /home/programming/space-nerds-in-space/.claude/worktrees/pbr-lab/labs
bin/pbr_lab-pbr --width 640 --height 640 --no-hud --fixed-dt \
  --sky /home/programming/pbr-lab-assets/sky/seed7-look13/seed7.ktx2 \
  --planet-maps /home/mounty/Programming/ecumene/out/earth/snis/earth \
  --control exposure=incident --control fov=38 \
  --pos 3570,250,2500 --look 3570,0,0 \
  --control-at 60 planet-spin=2.0 --control-at 60 planet-orbit=-1.0 \
  --shot-from 60 --shot-every 1 --frames 240 --video out.mp4 --video-fps 30
```

> **Note on exposure:** Use `--control exposure=incident` for calibrated relative albedos across planets (otherwise `exposure=frame` pulls white snow worlds down toward 18% grey). Use `exposure=frame` for night-side thermal/volcanic glow shots.

---

## 2. Work Completed

### A. Rocky, Icy & Living Worlds (Ecumene)
- **`b0aeb2d`, `a4511fc`, `20866f4`, `ea57c2f` — 6-material Earth-like detail maps & terrain:** Expanded detail system to `rock`, `soil`, `ice`, `grass`, `forest`, `water`, + `cloud` with `detail_mask2`; 10-octave domain-warped jagged coastlines; crisp alpine bedrock & treeline; matte white snow; reflective ocean wave normals & wind-gust roughness; calmer desert normals.
- **`d15e2f2`, `6280d36` — Seasons & Mars CO₂ / butterscotch dust:** Seasonal feathered terrain-coupled dry/CO₂ polar caps; Mars `obliquity_deg = 25.19` and `atmosphere = "co2"`; warm `air_haze_tint` export for rusty dust atmospheres and physical Rayleigh skies for arid worlds.
- **`1dc3ab2`, `666f896` — Asteroid-inspired craters, snow reflectance & multi-layer rocky PBR:** Softened cavity AO (`2.0 * sd`, floor `0.45`), aged crater rim slumping, fresh-slope brightening (`+22%`), deterministic per-crater depth/rim/profile variation (`hash_u(id)`, preserving parallel-vs-serial bit-identity), steeper `crater_slope = 2.25` on Moon/Mercury/Pluto/Callisto, multi-layer rocky roughness & `rock`/`soil` detail splits (maria vs. dust vs. ejecta vs. steep walls), and brighter snow reflectance (`snowball.toml` `albedo = 0.82`).
- **`8704366` — Physical clear coat (`detail_mask2.b`):** Smooth bare ice (Europa shell, Pluto N₂ glacier sheet, roughness `0.35`), wind-scoured sea ice (`0.22`), open liquid ocean (`0.55`), and molten lava glass (`0.85`), while rough snow stays matte (`0`).
- **`e95b4e2` — Europa double-ridged tectonic fissures:** Replaced the flat `+12 m` bump in `stamps.cpp` `lineae()` with sunken central medial troughs (`-0.22` to `-0.42 km`) flanked by raised double ridges and salt-stained cracks.
- **`4c92a2d` — Tidally locked "eyeball" worlds (`body.tidally_locked`):** Lifted `body.tidally_locked` into radial sub-stellar day-to-night temperature/moisture circulation and permanent sub-stellar convective cloud anvils; added `worlds/catalogue/eyeball.toml`, `arid_eyeball.toml`, and `lava_eyeball.toml`.
- **`ddb21a4` — Earth-like polish (cyclones, river deltas, alpine ribs):** Deterministic hemisphere-correct Coriolis ocean cyclone spirals with clear eyes in `rock_clouds.comp`; fertile emerald/olive coastal river deltas & wetlands; snow shedding on steep wind-scoured alpine peaks.
- **`7ccf7f2` — Star-driven alien vegetation (`star.spectral_type`):** Lifted `star.spectral_type` (`O/B/A/F/G/K/M`) to shift photosynthetic grass/forest pigments physically (M-dwarf dark crimson/burgundy, K-dwarf russet/amber, G-dwarf green, F-dwarf pale gold/cyan).
- **`5472611` — Io volcanic calderas & glowing night-side paterae:** Sunken steep-walled calderas (`-1.4` to `-2.8 km`), raised volcanic rims, mottled red pyroclastic plume fallout, glassy basalt floors, and active `980–1480 K` blackbody lava-lake hotspots glowing on Io's night side.
- **`7582ee0`, `24b7c52`, `6cf880f` — Catalogue & ringed rocky worlds:** Allowed rings on rocky/icy worlds (`is_giant()` ignores `giant.ring*`); added `worlds/catalogue/` (`ocean`, `jungle`, `snowball`, `desert`, `lava`, `hot_jupiter`, `eyeball`, `arid_eyeball`, `lava_eyeball`, `ringed_ocean`) and `worlds/rocky/` (`enceladus`, `ceres`).

### B. Gas & Ice Giants (Ecumene)
- **`5009901` — Full 8-family physical spectrum model:** Added `hydrocarbon` (Titan fitted to Karkoschka 1994), `sulfuric` (Venus H₂SO₄ + UV absorber), `alkali` (Class IV `P²` Na/K wings), and `silicate` (Class V high mineral deck); removed `NATIVE_COLOURS`.
- **`2a7da0f` — Smooth close-up giant shading:** 2-ring anisotropic Voronoi candidate gather in `shaders/shade.comp` + native `softness = 0.95` eliminates the dotted close-up texture.
- **`d3c6d4a` — Jupiter vs. Saturn differentiation:** Jupiter gains festoons (`wave_trains = 2`), outbreaks (`1`), polar cyclone rings (`2`), and bolder contrast/saturation; Saturn gets calmer laminar zonal flow (`turbulence = 0.25`, `detail = 0.25`), thicker golden haze (`0.55`), polar hexagon waves (`1`), and fuller rings (`ring_tau = 1.3`).
- **`5470cd2` — Giant & opaque-deck close-up cloud detail maps:** Periodic sheared cloud-filament and silky-streak detail tiles exported for all giants and opaque decks (Venus, Titan), weighted by local cloud-top relief.
- **`03648cf` — Settled giant storm wakes & two-level hot-Jupiter thermal glow:** Faster native storm ink recovery (`0.45× ink_fade`), stronger internal spiral structure, and two-level cloud-opacity thermal emission (`T_top + 340 K` glowing through dark belt rifts on the night side).

### C. SNIS `pbr_lab` Renderer & Exports
- **`b780818d`:** 6-material planet detail mask (`detail2` on unit 30) + 7-layer detail tile array with automatic legacy 5-layer fallback.
- **`3d6f3d12`:** Optional `air_haze_tint R G B` for warm mineral dust scattering.
- **`30660689`:** Planet clear coat sampled from `u_PDetailMask2.b` (`coat_rough = 0.14`).
- **`06d70151`:** `--control planet-orbit=DEG_PER_FRAME` turntable camera orbit around planet 0.
- **`a87a8462`, `55ac30ef`, `1b18b94f` + Ecumene `767a2f5`:** Normalized `PREFIX-height0..5.png` + `height_min_km`/`height_max_km` export; vertex height displacement (`u_HeightCube` on unit 31, `--control height-scale=1.0` default physical, `0..40` diagnostic boost); dynamic 4-tier spherified-cube planet LOD (`16 / 32 / 64 / 128` subdivs) selected per frame from projected screen size and active height displacement.
- **`90ecc5d6`:** Two-lobe Henyey-Greenstein forward scattering + translucent multiple scattering on backlit rings in `pbr_ring.shader`.

---

## 3. Verification Galleries (`out/gallery/snis-lab/`, blindweb `/b/ecumene/`)

- **Solar System (14 worlds):** `solar-system/01_inner_and_moons.png`, `solar-system/02_outer_system.png`
- **Catalogue & Exotic Worlds:** `catalogue/00_catalogue_sheet.png`, `01_tidally_locked_eyeballs.png`, `02_star_spectral_vegetation.png`, `03_ringed_ocean_enceladus_ceres.png`
- **Clear Coat, Europa Fissures & Io Hotspots:** `clearcoat/00_clearcoat_sheet.png`, `01_europa_fissures.png`, `02_io_volcanic_paterae.png`
- **Giants & Hot Jupiter:** `giants/08_temp_sweep_60_1800.png`, `09_jupiter_smooth_shade.png`, `10_jupiter_vs_saturn_turntable.png`, `11_jupiter_closeup_detail.png`, `12_phase3_storms_and_hot_jupiter.png`
- **Backlit Rings:** `saturn/07_backlit_ring_phase.png`
- **Height Displacement & Dynamic LOD:** `limb/01_height_displacement_limb.png`, `02_height_boost_1x_vs_20x.png`, `03_dynamic_lod_check.png`
- **360°/180° Terminator Turntables (MP4 + sheets):** `turntable/00_turntable_sheet.png`, `01_earth_ocean_turntable.png`, plus `snowball`, `moon`, `mercury`, `earth`, `ocean`, `jupiter`, `saturn` MP4s.

---

## 4. Planned Future Work (Prioritized)

1. **Promote turntable & contact-sheet tooling (`ROADMAP.md:127`):** Move the scratch 360°/180° terminator turntable and sheet scripts into `tools/turntable.py` (or `ecumene sheet`) so any `.toml` world can be baked and reviewed in one command.
2. **Lift remaining high-level physical history keys (`src/core/params.cpp:92, 112–114`):** Wire `body.age_gyr`, `history.crater_density`, `history.volcanism`, and `history.tectonics` into `rocky.cpp` so any rocky world can be authored purely from physical history/age without low-level `rock.*` knobs.
3. **Glacial fjords & macro aeolian desert ergs (`ROADMAP.md:178–179`):** Add U-shaped glacial carving along polar/snowball coastlines and large-scale wind-aligned desert sand seas in `rock_surface.comp` / `erosion.cpp`.
4. **Methane-lake / Hycean worlds & Titan surface peek (`ROADMAP.md:168, 189`):** Glossy dark hydrocarbon seas and organic dunes under orange haze (or near-IR surface reveal).
5. **Hardware limb-adaptive tessellation (optional GL 4.0+ upgrade):** Upgrade `pbr_lab`'s 4-tier discrete planet LOD to continuous per-patch TCS/TES tessellation driven by `screen_size * (1 - |N·V|) * displacement_amplitude` if SNIS moves past GL 3.3.
6. **Data-driven export profiles & KTX2 (`ROADMAP.md:53, 215`):** Configurable game export profiles (folding height into normals / clouds into albedo when a target engine lacks layers) and KTX2 output matching StarCanopy.
7. **Ecumene native viewer & triad integration (`ROADMAP.md:121, 200`):** Standalone interactive viewer showing Ecumene worlds against StarCanopy skies beside `asteroid-generator` moons.
