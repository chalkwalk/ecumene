# Third-party components

Ecumene is GPLv3. Every component below is GPLv3-compatible. A component is added
to this list in the same change that makes the code depend on it.

| Component | Use | Licence | Obligations |
|---|---|---|---|
| SDL3 (submodule `extern/SDL`, branch `release-3.4.x` at `faeec8332`, past 3.4.22: its Vulkan memory defragmentation moved buffers still in use, and bakes stopped repeating; go to the next 3.4 release once out) | GPU device and compute (SDL GPU), later window and input | zlib | Notice in documentation appreciated, not required |
| tinyexr (`extern/tinyexr`, `v3.2.0`: `tinyexr.h`, `exr_reader.hh`, `streamreader.hh`) | OpenEXR output | BSD-3-Clause, with OpenEXR code under ILM's BSD-style licence | Keep the notices (`LICENSE`, the header of `tinyexr.h`) |
| miniz (`extern/tinyexr`, as bundled with tinyexr `v3.2.0`) | ZIP compression for OpenEXR; zlib streams and CRC for Ecumene's own PNG writer | MIT | Keep the notice (`LICENSE.miniz`) |
| toml++ (`extern/tomlplusplus`, `v3.4.0`, single header) | World files | MIT | Keep the notice |

Measured data in the tree, not code:

| Data | Use | Terms |
|---|---|---|
| Full-disc spectra of Jupiter, Saturn, Uranus, Neptune and Titan, and methane's absorption (`tools/spectra/karkoschka1994_*.txt`; the methane table in `src/flow/spectrum_data.inc`): Karkoschka, E. (1994), *Icarus* 111, 174-192, from NMSU's PDS Atmospheres archive (https://atmos.nmsu.edu/planetary_datasets/) | Fitting giants' colours | The archive states no licence or terms. Published measurements, credited here and in `tools/spectra/README.md`; anyone who needs explicit permission should ask the archive |

Build-time only, not distributed: `glslc` (shaderc, Apache-2.0) compiles the GLSL
compute shaders to SPIR-V, which is embedded in the binary.

The vendored files are the same versions StarCanopy pins.

PNG is written by Ecumene's own code (`src/core/png.cpp`), not stb_image_write:
height needs 16-bit PNG, which stb_image_write does not write, and a PNG writer
over miniz is under a hundred lines.
