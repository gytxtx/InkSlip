"""PlatformIO pre-build hook to generate InkSlip built-in PROGMEM CJK font data."""

import importlib.util
import pathlib
import shutil
import subprocess
import sys

Import("env")  # noqa: F821

project_dir = pathlib.Path(env.subst("$PROJECT_DIR")).resolve()  # noqa: F821
repo_root = project_dir.parent
gen_script = repo_root / "tools" / "gen_builtin_fonts.py"


def _has_pillow(python_exe: str) -> bool:
    try:
        r = subprocess.run(
            [python_exe, "-c", "import PIL"],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            timeout=10,
        )
        return r.returncode == 0
    except Exception:
        return False


def _run_generator() -> None:
    if not gen_script.is_file():
        print(f"[FONT] WARNING: Generator script not found: {gen_script}", file=sys.stderr)
        return

    # Prefer running in-process when Pillow is available in PlatformIO's Python.
    if importlib.util.find_spec("PIL") is not None:
        sys.path.insert(0, str(gen_script.parent))
        try:
            import gen_builtin_fonts
            gen_builtin_fonts.run_generation(repo_root=repo_root)
            return
        finally:
            if str(gen_script.parent) in sys.path:
                sys.path.remove(str(gen_script.parent))

    # Fallback: if PlatformIO uses an isolated penv without Pillow, check system Python.
    for cand in ("python3", "python"):
        exe = shutil.which(cand)
        if exe and pathlib.Path(exe).resolve() != pathlib.Path(sys.executable).resolve():
            if _has_pillow(exe):
                subprocess.run([exe, str(gen_script)], check=False)
                return

    # Final fallback: emit stub data with WARNING banner using in-process generator.
    sys.path.insert(0, str(gen_script.parent))
    try:
        import gen_builtin_fonts
        gen_builtin_fonts.run_generation(repo_root=repo_root)
    finally:
        if str(gen_script.parent) in sys.path:
            sys.path.remove(str(gen_script.parent))


_run_generator()
