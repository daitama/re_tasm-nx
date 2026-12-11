"""tasm-nx (2026-12-11, the publish clean-up): apply(), kept from katamari-nx's tools/make_katamari_tomls.py (removed with
the base's other Katamari files) for tools/make_emu_toml.py and tools/make_test_toml.py."""
import re


def apply(text, keys):
    """Sets each key: in place where the base has it at the top level, else before the first [section] (the
    [input_p1] / [input_p2] tables stay last: a key after a table header belongs to that table)."""
    first_section = re.search(r'^\[', text, re.M)
    top_end = first_section.start() if first_section else len(text)
    for k, v in keys.items():
        pat = re.compile(r'^(\s*)' + re.escape(k) + r'\s*=.*$', re.M)
        m = pat.search(text, 0, top_end)
        if m:
            text = text[:m.start()] + f'{m.group(1)}{k} = {v}' + text[m.end():]
        else:
            text = text[:top_end].rstrip('\n') + f'\n{k} = {v}\n\n' + text[top_end:]
        first_section = re.search(r'^\[', text, re.M)
        top_end = first_section.start() if first_section else len(text)
    return text
