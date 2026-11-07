#!/usr/bin/env python3
"""A giant's reflectance spectrum from its physics, fitted to Karkoschka's (1994) measured ones.

Per wavelength, from the top down (isotropic two-stream layers, combined by adding):
  haze   photochemical aerosol: optical depth from the haze key; absorbs toward the blue
         (single-scattering co-albedo kh * exp(-(l - 350) / wh)); forward scattering g = 0.6,
         delta-scaled.
  gas    H2/He above the cloud deck: Rayleigh (cross-section 1.2e-31 m^2 at 550 nm, l^-4) and
         methane absorption (Karkoschka's coefficients, per km-amagat). The column comes from
         the deck's pressure and the gravity; methane's mixing ratio from the planet's mass
         (giants are enriched in heavy elements the less massive they are: about 4x solar for
         Jupiter, x10 for Saturn, x45 for the ice giants).
  deck   the cloud tops, a Lambert surface: albedo A0, stained by chromophores that absorb
         toward the blue: A0 * exp(-s * exp(-(l - 400) / ws)). Its pressure is where the
         adiabat from the key's temperature (T at 1 bar, T ~ P^0.29) reaches the family's
         condensation temperature.
The disc's geometric albedo is 2/3 of the plane albedo (a Lambert sphere), which is what the
maps carry: a renderer's Lambert shading gives back the measured disc.

  model.py fit       fit the free constants; prints them and each world's residual
  model.py show      colours with the constants below
"""
import numpy as np, os, sys
HERE = os.path.dirname(os.path.abspath(__file__))
G_CONST = 6.674e-11; M_JUP = 1.898e27; AMU = 1.6605e-27; LOSCHMIDT = 2.687e25

def load(n):
    rows = []
    for line in open(os.path.join(HERE, f'karkoschka1994_{n}.txt')):
        p = line.split()
        try: rows.append((float(p[0]), float(p[2]), float(p[3])))
        except (ValueError, IndexError): pass
    return np.array(rows)

D = load('jupiter'); LAM, KCH4 = D[:, 0], D[:, 1]

# the test worlds: T at 1 bar (the key), gravity, radius, haze key, family
WORLDS = {
    'jupiter': dict(T=165.0, g=24.79, R=71492, haze=0.2, fam='ammonia'),
    'saturn':  dict(T=135.0, g=10.44, R=60268, haze=0.45, fam='ammonia'),
    'uranus':  dict(T=76.0, g=8.87, R=25559, haze=0.5, fam='methane'),
    'neptune': dict(T=72.0, g=11.15, R=24764, haze=0.2, fam='methane'),
}
# condensation temperatures (K) of each family's deck at its partial pressure
T_COND = {'ammonia': 148.0, 'methane': 82.0}

def two_stream(tau, w):
    """Reflectance and transmittance of an isotropic layer (Kubelka-Munk form)."""
    g1, g2 = 2.0 - w, w
    k = np.sqrt(np.maximum(g1 * g1 - g2 * g2, 1e-12))
    e = np.exp(-k * tau)
    th, sech = (1 - e * e) / (1 + e * e), 2 * e / (1 + e * e)
    den = k + g1 * th
    return g2 * th / den, k * sech / den

def add(r_top, t_top, a_below):
    return r_top + t_top * t_top * a_below / (1.0 - r_top * a_below)

def methane_x(world):
    mass = world['g'] * (world['R'] * 1e3) ** 2 / G_CONST / M_JUP
    return min(0.05, 5.4e-4 * 4.0 * mass ** -0.8)

def deck_pressure(world, fam, P=None):
    t = P[f'{fam}_tc'] if P and f'{fam}_tc' in P else T_COND[fam]
    return (t / world['T']) ** (1 / 0.29)   # bar

def cia(lam):
    """H2-H2 collision-induced absorption's visible overtones, (4-0) near 640 nm and (3-0) near
    826 nm, as Gaussians relative to the (3-0) peak (Borysow; shapes approximate)."""
    return 0.12 * np.exp(-0.5 * ((lam - 640.0) / 14.0) ** 2) + np.exp(-0.5 * ((lam - 826.0) / 18.0) ** 2)

def spectrum(world, P, lam=LAM, kch4=KCH4, deck=1.0, stain_add=0.0, haze_mul=1.0):
    fam = world['fam']
    A0, s = P[f'{fam}_A'] * deck, P[f'{fam}_s'] + stain_add
    pb = deck_pressure(world, fam, P)
    ph = min(P['ph'], pb)                                      # the haze's base, bar
    def gas(p0, p1):
        col = (p1 - p0) * 1e5 / (2.3 * AMU * world['g'])        # molecules / m^2
        # collision-induced absorption grows as pressure squared: tau ~ (p1^2 - p0^2) / g
        t_cia = P['cia'] * (p1 * p1 - p0 * p0) / world['g'] * (165.0 / world['T']) * cia(lam)
        return 1.2e-31 * col * (550.0 / lam) ** 4, kch4 * methane_x(world) * col / (LOSCHMIDT * 1e3) + t_cia
    # above the haze's base: gas with the haze mixed through it (tropospheric haze)
    tr1, tm1 = gas(0.0, ph)
    h = world['haze'] * haze_mul
    tau_h = P['ch'] * h / (1.0 - min(h, 0.95))
    # cold hazes are coated in condensed hydrocarbon ices and absorb little (ice giants)
    dark = P['kh'] * np.clip((world['T'] - P['tc']) / 40.0, 0.0, 1.0)
    w_h = 1.0 - dark * np.exp(-(lam - 350.0) / P['wh'])
    gh = 0.6
    th_s = tau_h * (1 - w_h * gh); sc_h = th_s * w_h * (1 - gh) / (1 - w_h * gh)
    # the chromophore: a thin absorbing layer at the cloud tops, mixed into the upper layer
    # (Sromovsky et al. 2017, the "creme brulee" model); absorbs toward the blue
    t_chr = s * np.exp(-(lam - 400.0) / P['ws'])
    tot1 = th_s + tr1 + tm1 + t_chr
    r_1, t_1 = two_stream(tot1, (sc_h + tr1) / (tot1 + 1e-30))
    # below it, clear gas down to the deck
    tr2, tm2 = gas(ph, pb)
    r_2, t_2 = two_stream(tr2 + tm2 + 1e-12, tr2 / (tr2 + tm2 + 1e-30))
    a_deck = A0 + 0 * lam
    plane = add(r_1, t_1, add(r_2, t_2, a_deck))
    return plane

def geometric(plane): return plane * 2.0 / 3.0

BELT_SHARE = 0.35   # of the disc, roughly, on Jupiter and Saturn alike
METHANE_BELT = 0.85 # ice giants' belts: a darker deck, no chromophore

def belt(world, P):
    if world['fam'] == 'ammonia':
        return spectrum(world, P, deck=P['ammonia_bd'], stain_add=P['ammonia_bs'])
    return spectrum(world, P, deck=METHANE_BELT)

def disc(world, P):
    return geometric((1 - BELT_SHARE) * spectrum(world, P) + BELT_SHARE * belt(world, P))

# Jupiter's belts against its zones, linear, per channel: the geometric mean of Cassini's 2000
# map (0.63 0.44 0.31) and OPAL's (0.70 0.33 0.16), both downscaled; images are evidence for
# such ratios, not for absolute colour.
BELT_RATIO = np.array([0.66, 0.38, 0.22])

# --- the eye (eye.py's observer) on the full-resolution grid
def gauss(x, m, s1, s2): return np.exp(-0.5 * ((x - m) / np.where(x < m, s1, s2)) ** 2)
def cmf(l):
    x = 1.056*gauss(l,599.8,37.9,31.0)+0.362*gauss(l,442.0,16.0,26.7)-0.065*gauss(l,501.1,20.4,26.2)
    y = 0.821*gauss(l,568.8,46.9,40.5)+0.286*gauss(l,530.9,16.3,31.1)
    z = 1.217*gauss(l,437.0,11.8,36.0)+0.681*gauss(l,459.0,26.0,13.8)
    return np.stack([x, y, z], 1)
def sun(l):
    l = l * 1e-9; return 1 / (l ** 5 * (np.exp(6.62607e-34 * 2.998e8 / (l * 1.381e-23 * 5778)) - 1))
M = np.array([[3.2406,-1.5372,-0.4986],[-0.9689,1.8758,0.0415],[0.0557,-0.2040,1.0570]])
VIS = (LAM >= 380) & (LAM <= 780)
W = cmf(LAM[VIS]) * sun(LAM[VIS])[:, None]; WHITE = M @ W.sum(0)
def rgb(refl): return (M @ (W * refl[VIS][:, None]).sum(0)) / WHITE
def enc(c): c = np.clip(c, 0, 1); return np.where(c <= 0.0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - 0.055)

P0 = dict(ch=1.0, kh=0.5, wh=80.0, ph=0.4, tc=95.0, cia=0.03, methane_tc=110.0, ammonia_bd=0.6, ammonia_bs=1.0, ws=60.0, ammonia_A=0.95, ammonia_s=0.1, methane_A=0.9, methane_s=0.01)

def load_constants():
    f = os.path.join(HERE, 'model_constants.txt')
    if not os.path.exists(f): return dict(P0)
    return {k: float(v) for k, v in (l.split() for l in open(f) if l.strip())}

def fit():
    from scipy.optimize import minimize
    keys = list(P0)
    meas = {n: load(n)[:, 2] for n in WORLDS}
    band = (LAM >= 350) & (LAM <= 950)
    def cost(v):
        P = dict(zip(keys, v))
        if min(v) <= 0 or P['kh'] > 1 or P['ph'] > 3 or P['ammonia_bd'] > 1 or P['ammonia_A'] > 1 or P['methane_A'] > 1: return 1e9
        e = 0.0
        for n, w in WORLDS.items():
            m = disc(w, P)
            e += np.mean(((m - meas[n]) / meas[n])[band] ** 2)
            # and the colour an eye sees: weight it, it is what matters here
            e += 4.0 * np.sum((rgb(m) / rgb(meas[n]) - 1.0) ** 2)
            if n == 'jupiter':
                e += 2.0 * np.sum((rgb(belt(w, P)) / rgb(spectrum(w, P)) / BELT_RATIO - 1.0) ** 2)
        return e
    best = minimize(cost, [P0[k] for k in keys], method='Nelder-Mead',
                    options=dict(maxiter=20000, maxfev=20000, xatol=1e-5, fatol=1e-9))
    best = minimize(cost, best.x, method='Nelder-Mead', options=dict(maxiter=20000, maxfev=20000))
    P = dict(zip(keys, best.x))
    with open(os.path.join(HERE, 'model_constants.txt'), 'w') as f:
        for k in keys: f.write(f'{k} {P[k]:.5g}\n')
    return P

def show(P):
    for k, v in P.items(): print(f'  {k:10s} {v:.4g}')
    for n, w in WORLDS.items():
        meas = load(n)[:, 2]; m = disc(w, P)
        band = (LAM >= 350) & (LAM <= 950)
        err = np.sqrt(np.mean(((m - meas) / meas)[band] ** 2))
        cm, cr = rgb(m), rgb(meas)
        print(f'{n:8s} deck {deck_pressure(w, w["fam"], P):.2f} bar  CH4 {methane_x(w):.4f}  rms {100*err:4.1f}%  '
              f'p_V {cm @ [0.2126,0.7152,0.0722]:.3f} ({cr @ [0.2126,0.7152,0.0722]:.3f})  '
              f'sRGB(p) {(enc(cm)*255).round().astype(int)} ({(enc(cr)*255).round().astype(int)})')

def write_cpp(P):
    """src/flow/spectrum_data.inc: methane's coefficients over the eye's range and the constants."""
    out = os.path.join(HERE, '../../src/flow/spectrum_data.inc')
    m = (LAM >= 380) & (LAM <= 780)
    with open(out, 'w') as f:
        f.write('// Generated by tools/spectra/model.py cpp; do not edit.\n')
        f.write('// Methane absorption (1/km-amagat), Karkoschka 1994, vacuum wavelengths:\n')
        f.write(f'constexpr double SPEC_L0 = {LAM[m][0]:.1f}, SPEC_DL = 0.4;\n')
        f.write(f'constexpr int SPEC_N = {int(m.sum())};\n')
        f.write('constexpr float SPEC_CH4[SPEC_N] = {\n')
        v = KCH4[m]
        for i in range(0, len(v), 10):
            lit = lambda x: (lambda t: t if ('.' in t or 'e' in t) else t + '.0')(f'{x:.4g}') + 'f'
            f.write('    ' + ', '.join(lit(x) for x in v[i:i + 10]) + ',\n')
        f.write('};\n// The fitted constants (model.py fit):\n')
        for k, x in P.items():
            f.write(f'constexpr double SPEC_{k.upper()} = {x:.6g};\n')
    assert np.allclose(np.diff(LAM[m]), 0.4, atol=0.01), 'the grid is not uniform'
    print('wrote', os.path.normpath(out))

if __name__ == '__main__':
    if sys.argv[1:2] == ['cpp']: write_cpp(load_constants()); sys.exit()
    if sys.argv[1:2] == ['fit']: P = fit()
    else: P = load_constants()
    show(P)
