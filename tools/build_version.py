# DNSquachWatch firmware version stamped throughout the image.
Import("env")
import os


def get_version():
    # A bench override: SQW_VERSION=9.9.9 makes a build claim a version, so a
    # squad update nudge from it counts as newer on a board built from the
    # same tree. Never set in a release build.
    forced = os.environ.get("SQW_VERSION", "").strip()
    if forced:
        return forced
    from pathlib import Path
    import re
    header = Path(env.subst('$PROJECT_DIR')) / 'include/firmware_version.h'
    match = re.search(r'^#define DNSP_RELEASE_VERSION "([0-9]+\.[0-9]+\.[0-9]+)"$', header.read_text(), re.M)
    if not match:
        raise RuntimeError('Missing shared DNSP release version')
    return match.group(1)  # never infer release identity from a directory/tag


env.Append(BUILD_FLAGS=['-DFIRMWARE_VERSION=\\"%s\\"' % get_version()])

# The environment name, as SQW_ENV. A Bluetooth update is signed for exactly one
# build and the board checks the signature against its own name, so an image
# for a different board -- a different display driver, say -- is refused
# rather than installed as a white screen. See include/ota_ble.h.
# No firmware exception handlers: avoid unused C++ unwind tables.
env.Append(BUILD_FLAGS=['-fno-exceptions'])

env.Append(BUILD_FLAGS=['-DSQW_ENV=\\"%s\\"' % env["PIOENV"]])


# Partition-table validation must include storage used outside named partitions.
import runpy
from pathlib import Path
_project = Path(env.subst('$PROJECT_DIR'))
runpy.run_path(str(_project / 'tools/check_flash_layout.py'))['check'](_project)

# TFT_eSPI normally compiles its write clock into every transaction. Generate
# a narrow adapter without editing the installed library or changing touch/read
# clocks. Only these pinned ST7789 2.8-inch CYD targets use it; DMA is not used here.
if env['PIOENV'] in ('cyd', 'cyd-fast'):
    def runtime_display(env, node):
        source = Path(node.srcnode().get_abspath())
        header = source.parent / 'TFT_eSPI.h'
        if '#define TFT_ESPI_VERSION "2.5.43"' not in header.read_text():
            raise RuntimeError('Runtime display speed requires TFT_eSPI 2.5.43')
        transform = runpy.run_path(str(_project/'tools/runtime_display.py'))['patch']
        result = transform(source.read_text())
        destination = Path(env.subst('$BUILD_DIR'))/'dnsp-runtime'/'TFT_eSPI.cpp'
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists() or destination.read_text() != result:
            destination.write_text(result)
        return env.File(str(destination))
    env.AddBuildMiddleware(runtime_display, '*TFT_eSPI.cpp')

# Receive-side checks must precede NimBLE's allocations, not merely guard
# our callback after the device object/payload has already been allocated.
if env['PIOENV'] in ('cyd', 'cyd-fast'):
    def runtime_ble(env, node):
        source = Path(node.srcnode().get_abspath())
        properties = source.parent.parent / 'library.properties'
        if 'version=2.5.1' not in properties.read_text().splitlines():
            raise RuntimeError('BLE receive guard requires NimBLE-Arduino 2.5.1')
        transform = runpy.run_path(str(_project/'tools/runtime_ble.py'))['patch']
        result = transform(source.read_text())
        destination = Path(env.subst('$BUILD_DIR'))/'dnsp-runtime'/'NimBLEScan.cpp'
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists() or destination.read_text() != result:
            destination.write_text(result)
        return env.File(str(destination))
    env.AddBuildMiddleware(runtime_ble, '*NimBLEScan.cpp')

# Local ST7789 compatibility experiment; installed Arduino files are untouched.
if env['PIOENV'] in ('cyd', 'cyd-fast'):
    env.Append(BUILD_FLAGS=['-DDNSP_SD_COMPAT=1'])
    def runtime_sd(env, node):
        source = Path(node.srcnode().get_abspath())
        transform = runpy.run_path(str(_project/'tools/runtime_sd.py'))['patch']
        result = transform(source.read_text())
        destination = Path(env.subst('$BUILD_DIR'))/'dnsp-runtime'/'sd_diskio.cpp'
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists() or destination.read_text() != result:
            destination.write_text(result)
        return env.File(str(destination))
    env.AddBuildMiddleware(runtime_sd, '*sd_diskio.cpp')

# Keep the original touch filtering, pressure and rotation logic. Only its
# short SPI transport moves to GPIO so SD can exclusively own HSPI.
if env['PIOENV'] in ('cyd', 'cyd-fast'):
    def runtime_touch(env, node):
        source = Path(node.srcnode().get_abspath())
        transform = runpy.run_path(str(_project/'tools/runtime_touch.py'))['patch']
        result = transform(source.read_text())
        destination = Path(env.subst('$BUILD_DIR'))/'dnsp-runtime'/'XPT2046_Touchscreen.cpp'
        destination.parent.mkdir(parents=True, exist_ok=True)
        if not destination.exists() or destination.read_text() != result:
            destination.write_text(result)
        return env.File(str(destination))
    env.AddBuildMiddleware(runtime_touch, '*XPT2046_Touchscreen.cpp')

# Keep the filename and line in core diagnostics without embedding the
# developer's absolute Arduino package path at each call site (GCC 8+).
_framework = env.PioPlatform().get_package_dir('framework-arduinoespressif32')
env.Append(CCFLAGS=['-fmacro-prefix-map=' + str(_framework) + '=core'])

# Emit compile-time stack estimates alongside objects for the resource audit.
env.Append(CCFLAGS=["-fstack-usage"])

# Whole-program optimization removes duplicate wrappers and unused branches
# without dropping features or consuming history/security flash reservations.
env.Append(CCFLAGS=['-flto'], LINKFLAGS=['-flto'])
# ESP-IDF's prebuilt FreeRTOS archive references the Arduino entry point after
# GCC LTO's reachability pass. Root it explicitly so LTO preserves app_main.
env.Append(LINKFLAGS=['-Wl,-u,app_main'])
env.Append(LINKFLAGS=['-fuse-linker-plugin'])
# Native symbol tables let the pinned platform's per-library archivers index
# LTO objects; the final plugin-aware linker still performs optimization.
env.Append(CCFLAGS=['-ffat-lto-objects'])

# Xtensa branch-target padding favors speed over flash. CYD uses long calls
# and supports these instruction alignments; omit optional target NOP padding
# in the constrained image, retaining all features and partition sizes.
env.Append(CCFLAGS=['-mno-target-align'], LINKFLAGS=['-mno-target-align'])

# Apply LTO to every source-built library and Arduino core translation unit.
# Prebuilt ESP-IDF archives remain untouched. Middleware runs after the narrow
# runtime SD/touch/display adapters above, retaining their reviewed sources.
def source_lto(env,node):
    name=str(node).replace('\\','/')
    if not name.endswith(('.c','.cc','.cpp')):return node
    cxx=list(env['CXXFLAGS'])+['-flto','-ffat-lto-objects']
    if '/alley/' in name:
        cxx=[f for f in cxx if not f.startswith('-std=')]+['-std=gnu++17']
    # Allow compact value tables, never jump tables. Leave the IRAM receiver,
    # core and libraries on the platform defaults. This targets application
    # switch statements without reordering blocks for speed.
    codeflags = list(env["CCFLAGS"])
    src = Path(node.srcnode().get_abspath())
    # Generated drivers can be compiled with a relative or absolute filename
    # depending on whether the build directory is inside the project.
    if src.parent.name == 'dnsp-runtime':
        codeflags.append('-fmacro-prefix-map=' + str(src.parent) + '=drivers')
        if _project in src.parents:
            relative = src.parent.relative_to(_project)
            codeflags.append('-fmacro-prefix-map=' + str(relative) + '=drivers')
    if src.parent == _project / 'src' and src.name != "detection.cpp":
        codeflags += ['-ftree-switch-conversion', '-fno-reorder-blocks']
    return env.Object(node,CCFLAGS=codeflags+['-flto','-ffat-lto-objects'],CXXFLAGS=cxx)
env.AddBuildMiddleware(source_lto,'*')
