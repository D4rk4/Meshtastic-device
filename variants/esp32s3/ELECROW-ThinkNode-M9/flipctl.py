"""Compile M9 hooks in build-local copies of the pinned device-ui sources."""

from pathlib import Path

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
        staging.mkdir(parents=True, exist_ok=True)
        target = staging / source.name
        if not target.exists() or target.read_text(encoding="utf-8") != code:
            target.write_text(code, encoding="utf-8")
        return build_env.File(str(target))
    return node


env.AppendUnique(CPPPATH=[str(variant)])
env.AddBuildMiddleware(with_hooks, "*meshtastic-device-ui/source/*.cpp")
