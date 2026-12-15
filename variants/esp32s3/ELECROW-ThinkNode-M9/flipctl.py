"""Compile M9 hooks in build-local copies of the pinned device-ui sources."""

from pathlib import Path
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from SCons.Script import Import

    env: Any = None

Import("env")

variant = Path(env.subst("$PROJECT_DIR")) / "variants/esp32s3/ELECROW-ThinkNode-M9"
staging = Path(env.subst("$BUILD_DIR")) / "flipctl"
hooks = {
    "graphics/TFT/TFTView_320x240.cpp": (
        "    MeshtasticView::task_handler();",
        '    MeshtasticView::task_handler();\n    #include "FlipCtlBindings.inc"',
    ),
    "graphics/TFT/Themes.cpp": (
        "#define THEME(COLOR) (themeColor[COLOR][theme])",
        '#include "FlipCtlPalette.h"',
    ),
    "input/I2CKeyboardInputDriver.cpp": (
        "                if (keyValue != 0) {\n                    uint32_t outKey = keyValue;",
        "                if (keyValue != 0 && !flipctl::consume(keyValue, isSyntheticLongPress)) {\n"
        "                    uint32_t outKey = keyValue;",
    ),
}


def stage(build_env, source, code):
    staging.mkdir(parents=True, exist_ok=True)
    target = staging / source.name
    if not target.exists() or target.read_text(encoding="utf-8") != code:
        target.write_text(code, encoding="utf-8")
    return build_env.File(str(target))


def with_fonts(build_env, node):
    # Keep MUI glyphs available for scripts and symbols outside the FlipCTL character sets.
    source = Path(node.srcnode().get_abspath())
    size = source.stem.removeprefix("ui_font_montserrat_")
    if size not in ("12", "14", "16", "20"):
        return node
    code = source.read_text(encoding="utf-8")
    anchor = f"const lv_font_t {source.stem} ="
    if code.count(anchor) != 1:
        raise RuntimeError(f"Review the M9 font binding for {source.name}")
    return stage(
        build_env,
        source,
        code.replace(anchor, f"const lv_font_t mui_fallback_{size} ="),
    )


def with_hooks(build_env, node):
    source = Path(node.srcnode().get_abspath())
    for name, (anchor, replacement) in hooks.items():
        if not source.as_posix().endswith("/meshtastic-device-ui/source/" + name):
            continue
        code = source.read_text(encoding="utf-8")
        if code.count(anchor) != 1:
            raise RuntimeError(f"Review the M9 device-ui integration for {name}")
        code = code.replace(anchor, replacement)
        if name.endswith("TFTView_320x240.cpp"):
            code = '#include "FlipCtl.h"\n' + code
        elif name.endswith("I2CKeyboardInputDriver.cpp"):
            code = '#include "FlipCtlInput.h"\n' + code
        return stage(build_env, source, code)
    return node


env.AppendUnique(CPPPATH=[str(variant)])
env.AddBuildMiddleware(with_hooks, "*meshtastic-device-ui/source/*.cpp")
env.AddBuildMiddleware(
    with_fonts, "*meshtastic-device-ui/generated/ui_320x240/ui_font_montserrat_*.c"
)
