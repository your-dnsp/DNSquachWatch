"""Keep frequent renderer calls within Xtensa's direct call range."""
from hashlib import sha256
from pathlib import Path

# Reviewed Arduino-ESP32 2.0.14 classic ESP32 linker script. No SDK edits.
SDK_HASH = "088fa4cc051d1fe918bdaf03df9a8e52fcbc67b639f3d1dbcdc100d47fb60947"
ANCHOR = "    _text_start = ABSOLUTE(.);"

# With LTO the generic layout can separate a helper and its callers by more
# than 512 KiB. Put the large renderers and UI first, then common math, graphics
# and text helpers, then the rest of the application before SDK libraries.
# The linker still chooses short/long calls at each site. Select only the
# ordinary flash text of LTO objects (-mtext-section-literals) and the five
# named runtime objects with their literals. Leave IRAM and data rules alone.
ORDER = """
    *ltrans*.o(.text._ZN7Squachy* .text._ZN3Pet* .text._ZN8Alley* .text._ZN9AlertSkin*)
    *ltrans*.o(.text._ZN5Theme*)
    *ltrans*.o(.text._Z?ui* .text._Z??ui* .text._ZL??ui* .text._ZZ??ui*)
    *libm.a:lib_a-sf_sin.o(.literal .literal.* .text .text.*)
    *libm.a:lib_a-sf_cos.o(.literal .literal.* .text .text.*)
    *libm.a:lib_a-sf_lround.o(.literal .literal.* .text .text.*)
    *libgcc.a:_divsf3.o(.literal .literal.* .text .text.*)
    *libc.a:lib_a-snprintf.o(.literal .literal.* .text .text.*)
    *ltrans*.o(.text._ZNK* .text._ZZ* .text._ZN5Paint* .text._ZN8TFT_eSPI*
               .text._ZN11TFT_eSprite* .text._ZN5Print* .text.millis .text.pathToFileName
               .text._Z6random* .text._ZN6String* .text._ZN11Preferences*)
    *ltrans*.o(.text.*)
"""


def render_script(sdk: Path, build: Path) -> Path:
    original = (sdk / "ld" / "sections.ld").read_text(encoding="utf-8")
    if sha256(original.encode()).hexdigest() != SDK_HASH or original.count(ANCHOR) != 1:
        raise RuntimeError("Review the changed ESP32 flash layout before reordering renderer code")
    script = build / "render-sections.ld"
    text = original.replace(ANCHOR, ANCHOR + ORDER)
    if not script.exists() or script.read_text(encoding="utf-8") != text:
        script.write_text(text, encoding="utf-8")
    return script
