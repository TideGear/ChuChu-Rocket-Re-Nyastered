import io
import os
import pkgutil
import runpy
import subprocess
import sys
import warnings
from pathlib import Path

HERE = Path(__file__).resolve().parent / "ccr_tools"


def _inproc_exec(cmd, stdout=None, stderr=None):
    script = str(cmd[1])
    args = [str(x) for x in cmd[2:]]
    old_argv = sys.argv
    old_out, old_err = sys.stdout, sys.stderr
    buf = io.StringIO()
    try:
        sys.argv = [script] + args
        if stdout is not None and stdout is not subprocess.DEVNULL:
            if hasattr(stdout, "write"):
                sys.stdout = stdout
            else:
                sys.stdout = buf
        if stderr == subprocess.STDOUT:
            sys.stderr = sys.stdout
        elif stderr is not None and hasattr(stderr, "write"):
            sys.stderr = stderr
        code = 0
        try:
            runpy.run_module(Path(script).stem, run_name="__main__")
        except SystemExit as e:
            code = e.code if isinstance(e.code, int) else (0 if e.code is None else 1)
        return code, buf.getvalue()
    finally:
        sys.argv = old_argv
        sys.stdout, sys.stderr = old_out, old_err


def _unpack_data_files():
    """The setup scripts open their data files (image ids, fonts, Help layout) beside __file__. Chaquopy keeps those inside the APK and does not unpack them for scripts found through sys.path, so write them out."""
    for name in pkgutil.get_data("ccr_tools", "setup_files.txt").decode().split():
        if not name.endswith(".py"):
            target = HERE / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(pkgutil.get_data("ccr_tools", name))


def run(game_dir: str, cache_dir: str, work_dir: str) -> int:
    _unpack_data_files()
    warnings.simplefilter("ignore", ResourceWarning)   # Chaquopy turns these on; thousands of them buried the setup log
    if str(HERE) not in sys.path:
        sys.path.insert(0, str(HERE))

    orig_call = subprocess.call
    orig_run = subprocess.run

    def patched_call(cmd, *args, **kwargs):
        if isinstance(cmd, (list, tuple)) and len(cmd) >= 2 and str(cmd[1]).endswith(".py"):
            code, _ = _inproc_exec(cmd, stdout=kwargs.get("stdout"), stderr=kwargs.get("stderr"))
            return code
        return orig_call(cmd, *args, **kwargs)

    def patched_run(cmd, *args, **kwargs):
        if isinstance(cmd, (list, tuple)) and len(cmd) >= 2 and str(cmd[1]).endswith(".py"):
            capture = kwargs.get("capture_output", False)
            out_dst = io.StringIO() if capture else kwargs.get("stdout")
            code, text = _inproc_exec(cmd, stdout=out_dst, stderr=subprocess.STDOUT if capture else kwargs.get("stderr"))
            if kwargs.get("text", False):
                return subprocess.CompletedProcess(cmd, code, text if capture else "", "")
            return subprocess.CompletedProcess(cmd, code, text.encode("utf-8") if capture else b"", b"")
        return orig_run(cmd, *args, **kwargs)

    subprocess.call = patched_call
    subprocess.run = patched_run
    old_argv = sys.argv
    try:
        sys.argv = [str(HERE / "prepare.py"), "--game-files", game_dir, "--cache", cache_dir, "--work", work_dir]
        import prepare
        return int(prepare.main() or 0)
    finally:
        sys.argv = old_argv
        subprocess.call = orig_call
        subprocess.run = orig_run
