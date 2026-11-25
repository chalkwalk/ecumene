// The climate model's table (src/rock/climate.*, laid out in src/rock/rocky.cpp):
// per band, CLIMATE_STEPS rows of the band's temperature through the year, then
// (mean K, ice, rain, demand over Earth's), then (warmest K, coldest K, a lasting
// ice sheet 0/1, 0). The includer declares `ctable` (a readonly vec4 buffer).
#define CLIMATE_BANDS 90
#define CLIMATE_STEPS 48

// A row of the table at a latitude (degrees), between bands.
vec4 model_row(float lat, int row)
{
    float fb = clamp((lat + 90.0) / 180.0 * float(CLIMATE_BANDS) - 0.5, 0.0, float(CLIMATE_BANDS - 1));
    int b0 = int(floor(fb)), b1 = min(b0 + 1, CLIMATE_BANDS - 1);
    vec4 a = ctable[b0 * (CLIMATE_STEPS + 2) + row], c = ctable[b1 * (CLIMATE_STEPS + 2) + row];
    return mix(a, c, fb - float(b0));
}
