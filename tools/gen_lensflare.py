#!/usr/bin/env python3
"""Produit src/core/lensflaredata.inc à partir des tables de Halo de PhotoCraft
(crates/algo/src/lens_flare_data.rs, mesurées sur Photoshop). Usage : gen_lensflare.py [chemin de photocraft]"""
import os, re, sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
pc = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, '..', 'photocraft')
src = open(os.path.join(pc, 'crates/algo/src/lens_flare_data.rs'), encoding='utf8').read()
body = src[src.index('use super::lens_flare'):]
body = body.split('\n', 1)[1]
# Syntaxe Rust → expressions Python
py = re.sub(r'//[^\n]*', '', body)
py = re.sub(r'(?:pub\(super\) )?const (\w+): &\[\w+\]\s*=\s*&\[', r'\1 = [', py)
py = py.replace('];', ']')
py = re.sub(r'\b(Radial|Streak|Ray|Level) \{', r'dict(_k="\1",', py)
py = py.replace('}', ')')
py = re.sub(r'\b(\w+): ', r'\1=', py)
py = py.replace('&[', '[')
env = {}
exec(py, env)

out = ['// Tables de Halo produites par tools/gen_lensflare.py à partir de PhotoCraft (lens_flare_data.rs,',
       '// mesurées sur Photoshop) : ne pas modifier à la main.', '']
knots, radials, streaks, rays, levels = [], [], [], [], []
lens_levels = {}
for lens in ['ZOOM', 'PRIME35', 'PRIME105', 'MOVIE_PRIME']:
    first = len(levels)
    for lv in env[lens]:
        r0 = len(radials)
        for r in lv['radial']:
            k0 = len(knots)
            knots.extend(r['knots'])
            radials.append((r['t'], r['perp'], k0, len(r['knots'])))
        s0 = len(streaks)
        streaks.extend(lv['streaks'])
        y0 = len(rays)
        rays.extend(lv['rays'])
        levels.append((lv['brightness'], r0, len(lv['radial']), s0, len(lv['streaks']), y0, len(lv['rays'])))
    lens_levels[lens] = (first, len(levels) - first)

f = lambda v: repr(float(v)) + 'f'
out.append('static constexpr FlareKnot kFlareKnots[] = {')
out += ['    {%s, {%s, %s, %s}},' % (f(d), f(c[0]), f(c[1]), f(c[2])) for d, c in knots]
out.append('};')
out.append('static constexpr FlareRadial kFlareRadials[] = {')
out += ['    {%s, %s, %d, %d},' % (f(t), f(p), k, n) for t, p, k, n in radials]
out.append('};')
out.append('static constexpr FlareStreak kFlareStreaks[] = {')
out += ['    {%s, %s, %s, %s, %s, %s, {%s, %s, %s}},' % (f(s['t']), f(s['perp']), f(s['angle']), f(s['half']), f(s['taper']), f(s['width']), *map(f, s['rgb'])) for s in streaks]
out.append('};')
out.append('static constexpr FlareRay kFlareRays[] = {')
out += ['    {%s, %s, %s, %s, {%s, %s, %s}},' % (f(r['angle']), f(r['r0']), f(r['r1']), f(r['fade']), *map(f, r['rgb'])) for r in rays] or ['    {}']
out.append('};')
out.append('static constexpr FlareLevel kFlareLevels[] = {')
out += ['    {%s, %d, %d, %d, %d, %d, %d},' % (f(l[0]), *l[1:]) for l in levels]
out.append('};')
out.append('// Zoom 50-300, 35 mm, 105 mm, Film : premier niveau et nombre de niveaux')
out.append('static constexpr int kFlareLens[4][2] = {%s};' % ', '.join('{%d, %d}' % lens_levels[k] for k in ['ZOOM', 'PRIME35', 'PRIME105', 'MOVIE_PRIME']))
open(os.path.join(root, 'src/core/lensflaredata.inc'), 'w', encoding='utf8').write('\n'.join(out) + '\n')
print(len(knots), 'nœuds', len(radials), 'disques', len(streaks), 'traînées', len(rays), 'rayons', len(levels), 'niveaux')
