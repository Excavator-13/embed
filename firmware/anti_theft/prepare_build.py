"""Stage task nine in the local OpenHarmony 4.1 cache used for diagnostics."""
from pathlib import Path
import shutil

here = Path(__file__).resolve().parent
source = here.parent / 'artifacts/ohos41-cache/source'
demo = source / 'vendor/hihope/HIHOPE-HH-SLHSP104/demo'
for folder, files in {
    'anti_theft': ['BUILD.gn', 'main.c', 'guard.c', 'guard.h'],
    'motor_demo': ['encoder.c', 'encoder.h', 'motor_logic.h'],
    'led_demo': ['bsp_led.c', 'bsp_led.h'],
}.items():
    (demo / folder).mkdir(exist_ok=True)
    for name in files:
        shutil.copyfile(here.parent / folder / name, demo / folder / name)

# Reuse the diagnostic build and image checks without changing its demo selection.
script = (source / '.embed-build-diagnostics.sh').read_text()
script = script.replace('case "$project" in', '''case "$project" in
        anti_theft) marker='GUARD READY' ;;''')
script = script.replace('(?:led_demo|', '(?:anti_theft|led_demo|')
script = script.replace('for project in "$@"; do', '''backup=$(mktemp -d)
cp "$product/BUILD.gn" "$backup/product"
cp "$product/demo/BUILD.gn" "$backup/demo"
trap 'cp "$backup/product" "$product/BUILD.gn"; cp "$backup/demo" "$product/demo/BUILD.gn"' EXIT
for project in anti_theft; do''')
(source / '.embed-build-guard.sh').write_text(script)
