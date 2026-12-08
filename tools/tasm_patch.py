#!/usr/bin/env python3
"""tasm-nx (2026-12-08; the user: "perubahan teks dan buttonnya itu sebaiknya di bundle dalam nro, jadi kita tetap tidak
merubah isi game ISO"): the button icons (tools/wiiu_icons.py) and the texts that name the Xbox 360 or Xbox LIVE, as a
list of changed bytes the NRO lays over the game's own files while it reads them. The files on the SD card stay as they
came from the disc.

  python tools/tasm_patch.py --xbox ../game/disc/Data [--wiiu out/wiiu/content/Data] [--out out/tasm_patch.bin]

Without --wiiu only the texts. app/CMakeLists.txt puts out/tasm_patch.bin into the NRO when it is there (app/src/
tasm_patch.cpp reads it). It is made from YOUR OWN copies and holds parts of them (compressed sectors, Wii U pictures): it
is git-ignored, and an NRO with it is for your own use only, not to be shared.

A text keeps its length (spaces at its end): the tables after it stay where they are."""
import argparse
import os
import struct
import sys
import tempfile

import wiiu_icons as W

PAGE = 4096
EDITS = {  # old text -> new text, not longer
    # Main: the leaderboards
    'You are not connected to Xbox LIVE. In order to view the leaderboards, please sign into Xbox LIVE and try again.':
        'You are not connected to the network. In order to view the leaderboards, please connect and try again.',
    'You are not connected to Xbox LIVE. In order to view the leaderboards, please sign in to Xbox LIVE and try again.':
        'You are not connected to the network. In order to view the leaderboards, please connect and try again.',
    "Vous n'êtes pas connecté au Xbox LIVE. Pour accéder aux classements, connectez-vous au Xbox LIVE et réessayez.":
        "Vous n'êtes pas connecté au réseau. Pour accéder aux classements, connectez-vous et réessayez.",
    'Du bist nicht mit Xbox LIVE verbunden. Um die Bestenlisten anzusehen, melde dich bei Xbox LIVE an und versuche es erneut.':
        'Du bist nicht mit dem Netzwerk verbunden. Um die Bestenlisten anzusehen, verbinde dich und versuche es erneut.',
    'Non sei connesso a Xbox LIVE. Per visualizzare le classifiche, connettiti a Xbox LIVE e riprova.':
        'Non sei connesso alla rete. Per visualizzare le classifiche, connettiti e riprova.',
    'No estás conectado a Xbox LIVE. Para ver los marcadores, inicia sesión en Xbox LIVE y vuelve a intentarlo.':
        'No estás conectado a la red. Para ver los marcadores, conéctate y vuelve a intentarlo.',
    # FrontScreen: the main menu's line and the leaderboards
    'You must be signed in to Xbox LIVE to access the online features of this title.':
        'You must be connected to the network to use the online features of this game.',
    'You must be connected to\nXbox LIVE to view Leaderboards': 'You must be connected to\nthe network for Leaderboards',
    'Vous devez être connecté à Xbox LIVE pour accéder aux fonctionnalités en ligne de ce jeu.':
        'Vous devez être connecté au réseau pour accéder aux fonctionnalités en ligne de ce jeu.',
    'Vous devez être connecté à \nXbox LIVE pour voir les classements.':
        'Vous devez être connecté au \nréseau pour voir les classements.',
    'Du musst bei Xbox LIVE angemeldet sein, um auf Online-Funktionen zugreifen zu können.':
        'Du musst mit dem Netz verbunden sein, um Online-Funktionen nutzen zu können.',
    'Du musst mit Xbox LIVE verbunden sein,\num die Bestenlisten zu sehen':
        'Du musst mit dem Netz verbunden sein,\num die Bestenlisten zu sehen',
    "Per accedere alle caratteristiche online di questo titolo occorre aver effettuato l'accesso a  Xbox LIVE.":
        'Per accedere alle caratteristiche online di questo titolo occorre essere connessi alla rete.',
    'Devi essere connesso a\nXbox LIVE per visualizzare le classifiche':
        'Devi essere connesso alla\nrete per visualizzare le classifiche',
    'Debes iniciar sesión en Xbox LIVE para acceder a las características en línea de este título.':
        'Debes estar conectado a la red para acceder a las características en línea de este título.',
    'Para ver los marcadores debes\nestar conectado a Xbox LIVE.': 'Para ver los marcadores debes\nestar conectado a la red.',
}
# The other texts: the console's and the controller's name taken out. In this order.
WORDS = [
    ('deine Xbox 360 Konsole', 'deine Konsole'), ('deine Xbox 360 nicht', 'deine Konsole nicht'),
    ('your Xbox 360 console', 'your console'), ('the Xbox 360 Console', 'the console'),
    ('The Xbox 360 Controller', 'The controller'), ('the Xbox 360 Controller', 'the controller'),
    ('console Xbox 360', 'console'), ('consola Xbox 360', 'consola'), ('manette Xbox 360', 'manette'),
    ('controller Xbox 360', 'controller'), ('Xbox 360 Controller', 'Controller'), ('Mando Xbox 360', 'mando'),
]


def texts(package, name):
    """Every UTF-16 text with "Xbox" in it."""
    d, at, n = package.data, 0, 0
    key = 'Xbox'.encode('utf-16-be')
    while True:
        at = d.find(key, at)
        if at < 0:
            print('%s: %d texts' % (name, n))
            return
        s = at
        while d[s - 2:s] != b'\0\0':
            s -= 2
        e = at
        while d[e:e + 2] != b'\0\0':
            e += 2
        old = bytes(d[s:e]).decode('utf-16-be')
        new = EDITS.get(old)
        if new is None:
            new = old
            for a, b in WORDS:
                new = new.replace(a, b)
        if 'Xbox' in new or len(new) > len(old):
            raise SystemExit('%s: no new text for %r' % (name, old))
        end = '\n' if old.endswith('\n') else ''
        new = new[:len(new) - len(end)]
        d[s:e] = (new.ljust(len(old) - len(end)) + end).encode('utf-16-be')
        n += 1
        at = e


def fnv(b):
    h = 0xCBF29CE484222325
    for x in b:
        h = (h ^ x) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return h


def ranges(old, new):
    out, i = [], 0
    while i < len(old):
        j = i
        while j < len(old) and old[j:j + PAGE] != new[j:j + PAGE]:
            j += PAGE
        if j > i:
            out.append((i, new[i:min(j, len(old))]))
        i = max(j, i + PAGE) if j > i else i + PAGE
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--xbox', required=True, help="the Xbox 360 disc's Data folder (read only)")
    ap.add_argument('--wiiu', help="the Wii U version's Data folder (Main.pkz, Common.pkz)")
    ap.add_argument('--out', default='out/tasm_patch.bin')
    a = ap.parse_args()
    files = []  # (name, variant, the original, the new one)

    def add(name, variant, change):
        path = os.path.join(a.xbox, name)
        p = W.Package(path)
        change(p)
        texts(p, name)
        old = p.raw
        with tempfile.TemporaryDirectory() as t:
            tmp = os.path.join(t, name)
            p.save(tmp)
            if W.Package(tmp).data != p.data:
                raise SystemExit('%s does not read back' % name)
            new = open(tmp, 'rb').read()
        if len(new) > len(old):
            raise SystemExit('%s: %d bytes, more than the original %d' % (name, len(new), len(old)))
        files.append((name, variant, old, new.ljust(len(old), b'\0')))

    if a.wiiu:
        w = W.Package(os.path.join(a.wiiu, 'Main.pkz'))
        wres = {r[4]: r for r in reversed(W.resources(w.data))}
        blocks, _, _ = W.wiiu_texture(w.data, wres['Font_Text_01_texture_0'])
        art = W.decode_bc3(blocks), {g[5]: g for _, g in W.glyphs(w.data, wres['Font_Text_01'])}

        def fonts(faces):
            icons = dict(W.ICONS)
            for k, v in enumerate(faces):
                icons[0x300 + k] = icons[0x31D + k] = v

            def change(p):
                xres = {r[4]: r for r in reversed(W.resources(p.data))}
                for name in W.FONTS:
                    W.patch_font(p.data, xres, w.data, wres, name, icons, art, None)
            return change
        add('Main.pkz', 1, fonts(W.BY_POSITION))
        add('Main.pkz', 2, fonts(W.BY_LETTER))
        wc = W.Package(os.path.join(a.wiiu, 'Common.pkz'))
        add('Common.pkz', 0, lambda p: W.patch_loading(p.data, wc.data))
    else:
        add('Main.pkz', 0, lambda p: None)
        add('Common.pkz', 0, lambda p: None)
    add('FrontScreen.pkz', 0, lambda p: None)
    add('Legal.pkz', 0, lambda p: None)

    # "TASMPAT1", files; each: name[24], variant, ranges, size, FNV-1a of the original's first 4096 bytes; then every
    # range: file, offset, length, where its bytes are (all little endian); then the bytes.
    heads, table, data = [], [], b''
    for i, (name, variant, old, new) in enumerate(files):
        r = ranges(old, new)
        heads.append(struct.pack('<24sIIQQ', name.encode(), variant, len(r), len(old), fnv(old[:4096])))
        for off, b in r:
            table.append((i, off, len(b), len(data)))
            data += b
        print('%s (variant %d): %d of %d KB changed in %d ranges' % (name, variant, sum(len(b) for _, b in r) >> 10,
                                                                    len(old) >> 10, len(r)))
    start = 16 + len(heads) * 48 + len(table) * 16
    with open(a.out, 'wb') as f:
        f.write(struct.pack('<8sII', b'TASMPAT1', len(files), len(table)) + b''.join(heads))
        for i, off, n, at in table:
            f.write(struct.pack('<4I', i, off, n, start + at))
        f.write(data)
    print('%s: %d KB (your own use only: not to be shared)' % (a.out, (start + len(data)) >> 10))


if __name__ == '__main__':
    sys.exit(main())
