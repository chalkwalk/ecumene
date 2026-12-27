// The climate model's table (src/rock/climate.*, laid out in src/rock/rocky.cpp):
// per band, CLIMATE_STEPS rows of the band's temperature through the year, then
// (mean K, ice, rain, demand over Earth's), then (warmest K, coldest K, a lasting
// ice sheet 0/1, 0). After the bands, the same climate on a map: a cube of
// 6 x CLIMATE_MAP_N squared, each (the year's mean K, the season's, the warmest,
// a lasting ice sheet 0/1), at the sea's level; and a second such cube, (the part
// of the year the sea is frozen, the part at the year's ice edge, 0, 0). The includer declares `ctable` (a
// readonly vec4 buffer), and has cube.glsl and grid.glsl.
#define CLIMATE_BANDS 90
#define CLIMATE_STEPS 48
#define CLIMATE_MAP_N 32

// A row of the table at a latitude (degrees), between bands.
vec4 model_row(float lat, int row)
{
    float fb = clamp((lat + 90.0) / 180.0 * float(CLIMATE_BANDS) - 0.5, 0.0, float(CLIMATE_BANDS - 1));
    int b0 = int(floor(fb)), b1 = min(b0 + 1, CLIMATE_BANDS - 1);
    vec4 a = ctable[b0 * (CLIMATE_STEPS + 2) + row], c = ctable[b1 * (CLIMATE_STEPS + 2) + row];
    return mix(a, c, fb - float(b0));
}

vec4 map_cell(ivec3 c, ivec2 o, int cube)
{
    return ctable[uint(CLIMATE_BANDS * (CLIMATE_STEPS + 2) + cube * 6 * CLIMATE_MAP_N * CLIMATE_MAP_N) + grid_index(grid_offset(c, o, CLIMATE_MAP_N), CLIMATE_MAP_N)];
}

// The map in a direction, between its cells: its first cube or its second.
vec4 model_cube(vec3 d, int cube)
{
    vec3 fp = cube_face_point(d);
    vec2 x = (fp.yz * 0.5 + 0.5) * float(CLIMATE_MAP_N) - 0.5;
    ivec2 i0 = ivec2(floor(x));
    vec2 w = x - vec2(i0);
    ivec3 c = ivec3(i0, int(fp.x));
    return mix(mix(map_cell(c, ivec2(0, 0), cube), map_cell(c, ivec2(1, 0), cube), w.x),
               mix(map_cell(c, ivec2(0, 1), cube), map_cell(c, ivec2(1, 1), cube), w.x), w.y);
}

vec4 model_map(vec3 d) { return model_cube(d, 0); }
