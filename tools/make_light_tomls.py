#!/usr/bin/env python3
"""tasm-nx (2026-12-12, docs/tasm-notes.md 80): the performance ladder for console tests, one tasm.toml a step, from the
lightest the port can go (1) up to today's settings (6). The keys go above the first table of app/tasm_switch.toml.

  python tools/make_light_tomls.py OUT_DIR [--ryujinx EXTRA_TOML]
--ryujinx: for the emulator instead: the step's keys, then EXTRA_TOML's lines whose keys the step does not set."""
import argparse
import os
import re
import tomllib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORE3 = {'switch_thread_cores': '"AK::EventManage=0xF,@82C0A770=0x1F,@82B13548=0x1F,XMA Decoder=0x1F"',
         'switch_thread_priorities': '"Main XThread=0x3A,AK::EventManage=0x39"'}


def fixed(lines):
    return {f'banjo_renut_{k}_{m}': v for m in ('handheld', 'docked')
            for k, v in (('dynamic_resolution', 'false'), ('render_height', lines))}


def low(lines):
    return {f'banjo_renut_dynamic_{m}_low': lines for m in ('handheld', 'docked')}


def shadows(far, mid, keep):
    return {'tasm_shadow_far_interval': far, 'tasm_shadow_mid_interval': mid, 'tasm_shadow_keep_move': keep}


def effects(on):
    return {k: 'true' if k[5:] in on else 'false' for k in ('tasm_dof', 'tasm_motion_blur', 'tasm_ssao')}


ALL_FX = 1 | 2 | 4 | 8 | 64 | 2048 | 4096 | 8192 | 32768 | 65536 | 131072  # fog and colour grading stay
STEPS = {
    1: ('paling ringan, resolusi tetap 360, tanpa batas fps', {
        'frame_cap': '"Off"', 'tasm_cull_small': 80, 'tasm_city_distance': 20, 'tasm_city_detail': 10, 'tasm_city_density': 25,
        **shadows(120, 30, 60), **effects(()), 'tasm_post_fx_off': ALL_FX, 'tasm_texture_lod_bias': 1.5,
        'banjo_renut_smaa': 'false', 'banjo_renut_anisotropy_cap': 1, **fixed(360), **CORE3}),
    2: ('ringan, resolusi 360-720', {
        'tasm_cull_small': 30, 'tasm_city_distance': 40, 'tasm_city_detail': 20, 'tasm_city_density': 25,
        **shadows(120, 8, 60), **effects(()), 'tasm_post_fx_off': ALL_FX, 'tasm_texture_lod_bias': 1.0,
        'banjo_renut_smaa': 'false', 'banjo_renut_anisotropy_cap': 1, **low(360), **CORE3}),
    3: ('sedang, resolusi 432-720', {
        'tasm_cull_small': 30, 'tasm_city_detail': 40, 'tasm_city_density': 50, **shadows(60, 4, 40), **effects(()),
        'tasm_texture_lod_bias': 0.5, 'banjo_renut_smaa': 'false', **low(432), **CORE3}),
    4: ('mendekati normal, resolusi 486-720', {
        'tasm_cull_small': 15, 'tasm_city_detail': 0, 'tasm_city_detail_auto_lowest': 30, 'tasm_city_density': 0,
        **shadows(20, 2, 30), **effects(('dof', 'motion_blur')), **low(486), **CORE3}),
    5: ('setelan sekarang ditambah core 3 dan resolusi 486-720', {**low(486), **CORE3}),
    6: ('setelan sekarang (pembanding)', {}),
}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--ryujinx')
    a = ap.parse_args()
    with open(os.path.join(ROOT, 'app', 'tasm_switch.toml'), encoding='utf-8') as f:
        player = f.read()
    for n, (what, keys) in STEPS.items():
        keys = {'log_level': '"info"', **keys}
        if a.ryujinx:
            with open(a.ryujinx, encoding='utf-8') as f:
                rest = ''.join(l for l in f if l.split('=')[0].strip() not in keys)
            text = ''.join(f'{k} = {v}\n' for k, v in keys.items()) + rest
        else:
            text = player
            extra = f'\n# Uji konsol 20, tingkat {n}: {what}. Hapus sesudah uji.\n'
            for k, v in keys.items():
                line = re.compile(r'^%s\s*=.*$' % re.escape(k), re.M)
                if line.search(text):
                    text = line.sub(f'{k} = {v}', text)
                else:
                    extra += f'{k} = {v}\n'
            at = '# and is not read as a setting.\n'
            if text.count(at) != 1:
                raise SystemExit('make_light_tomls: app/tasm_switch.toml: the place for the extra settings not found')
            text = text.replace(at, at + extra)
        got = tomllib.loads(text)
        missing = [k for k in keys if k not in got]
        if missing:
            raise SystemExit(f'make_light_tomls: step {n}: not at the top level: {missing}')
        d = os.path.join(a.out, str(n))
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, 'tasm.toml'), 'w', encoding='utf-8', newline='\n') as f:
            f.write(text)
        print(n, what, len(keys), 'keys')


if __name__ == '__main__':
    main()
