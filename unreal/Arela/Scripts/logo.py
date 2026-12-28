"""Makes the two logos of the start of the game from the logotype of the brand of Toxolabs.

python3 logo.py <toxolabs-logotipo-sobre-verde.svg>   needs rsvg-convert
"""

import re
import subprocess
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "Content/Logo"
INK = "#ffffff"  # the game paints it with the tone of the title
# One ink: the light still falls on the cube from the left.
FACES = {"#ffe680": 1.0, "#ffd43b": 0.72, "#f5b700": 0.46}

svg = re.sub(r"<rect.*?/>", "", Path(sys.argv[1]).read_text(), flags=re.DOTALL)
svg = re.sub(r'viewBox="[^"]*"', 'viewBox="56 12 378 143"', svg, count=1)
svg = re.sub(r'\swidth="456.73"\s+height="222.20"', "", svg, count=1)
one = svg
for face, ink in FACES.items():
    # Without the hairline of the brand's version: through a dim face it would show.
    one = one.replace(f'stroke="{face}"', 'stroke="none"')
    one = one.replace(f'fill="{face}"', f'fill="{INK}" fill-opacity="{ink}"')
# The stem ends in a point under the cube, with a thin gap: it would show through the faces.
one = one.replace(
    "<defs",
    """<mask id="gap" maskUnits="userSpaceOnUse" x="0" y="0" width="100" height="100">
    <rect width="100" height="100" fill="white"/><polygon fill="black" stroke="black"
    points="50,8 63.86,16 63.86,32 50,40 36.14,32 36.14,16" stroke-width="1.6"/></mask><defs""",
    1,
)
one = one.replace('d="M 50,38.412 L 50,94"', 'd="M 50,36 L 50,94" mask="url(#gap)"')
one = re.sub(r"fill:#[0-9a-f]{6}", f"fill:{INK}", one)
one = re.sub(r"#(e8f1dc|a9c99a)", INK, one)
OUT.mkdir(exist_ok=True)
for name, text in (("toxolabs", one), ("toxolabs-colour", svg)):
    subprocess.run(
        ["rsvg-convert", "-w", "2048", "-o", str(OUT / f"{name}.png")],
        input=text.encode(),
        check=True,
    )
