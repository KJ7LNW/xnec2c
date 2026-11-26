#!/usr/bin/env python3.11
"""Run the in-tree xnec2c, or each run of a test suite, on a private Xvnc display that closes when the run exits.

Xvnc listens on no network port; a VNC viewer attaches through a socket in the run directory.
"""

import argparse
import importlib.util
import os
from pathlib import Path
import signal
import subprocess
import sys
from typing import TextIO

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = Path(sys.argv[0]).name
DISPLAY_LOG = "display.log"
VIEWER_SOCKET = "vnc.sock"
XNEC2C = ROOT / "src" / "xnec2c"


def pr_message(severity: str, subject: str, state: str) -> None:
    """Write one program: severity: subject: state line to standard error."""
    print(f"{PROGRAM}: {severity}: {subject}: {state}", file=sys.stderr, flush=True)


def pr_info(subject: str, state: str) -> None:
    """Report a state the run reached."""
    pr_message("info", subject, state)


def pr_err(subject: str, state: str) -> None:
    """Report a failure the run met."""
    pr_message("err", subject, state)


def software_gl_environment(egl_vendor: Path | None) -> dict[str, str]:
    """Return the process environment selecting software GL and the EGL vendor for Xvnc and xnec2c."""
    if egl_vendor is None:
        # glvnd selects the EGL vendor from its installed manifests
        vendor_environment = {}
    else:
        vendor_environment = {"__EGL_VENDOR_LIBRARY_FILENAMES": str(egl_vendor)}

    # Render GL in software, since Xvnc has no rendering device; Xvnc's GLX loads the same EGL vendor
    return dict(os.environ, **vendor_environment, LIBGL_ALWAYS_SOFTWARE="1")


def start_display(gl_environment: dict[str, str], viewer_socket: Path, glx: bool,
                  log: TextIO) -> tuple[subprocess.Popen[bytes], str]:
    """Start Xvnc and return it with the display number it reports, empty when it exits first."""
    glx_options = [] if glx else ["-extension", "GLX"]
    reader, writer = os.pipe()
    with os.fdopen(reader) as ready:
        server = subprocess.Popen(["Xvnc", "-displayfd", str(writer), "-rfbport", "-1",
                                   "-rfbunixpath", str(viewer_socket), "-localhost", "-nolisten", "tcp",
                                   *glx_options],
                                  env=gl_environment, stdout=log, stderr=subprocess.STDOUT, pass_fds=(writer,))

        # Close the parent's copy so the read ends when Xvnc exits without reporting
        os.close(writer)
        number = ready.readline().strip()
    return server, number


def run_app(gl_environment: dict[str, str], run_dir: Path, display: str, command: list[str],
            timeout: float | None) -> int:
    """Run the command, xnec2c or a program running it, on the display with its home in the run directory and
    return its exit status; once timeout seconds pass, kill it with every process it started, while None waits for
    its own exit."""

    # Keep the app's settings out of the user's home
    environment = dict(gl_environment, DISPLAY=display, GDK_BACKEND="x11", HOME=str(run_dir),
                       XDG_CONFIG_HOME=str(run_dir / "config"), XDG_CACHE_HOME=str(run_dir / "cache"))

    # Its own process group holds the command and each process it starts, eg gdb and the xnec2c gdb debugs; with no
    # terminal on its input, gdb leaves xnec2c in that group
    process = subprocess.Popen(command, env=environment, stdin=subprocess.DEVNULL, process_group=0)
    try:
        process.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        process.wait()
        pr_err(Path(command[0]).name, f"killed at its {timeout:g} s deadline")
        status = 128 + signal.SIGKILL
    else:
        if process.returncode < 0:
            pr_err(Path(command[0]).name, f"terminated by {signal.Signals(-process.returncode).name}")
            status = 128 - process.returncode
        else:
            # The command reports its own failures
            status = process.returncode
    return status


def run_on_display(run_dir: Path, glx: bool, egl_vendor: Path | None, command: list[str],
                   timeout: float | None) -> int:
    """Run the command on a private display that closes when the command exits, killing the command once timeout
    seconds pass unless timeout is None, and return its exit status."""
    viewer_socket = run_dir / VIEWER_SOCKET
    run_dir.mkdir(parents=True, exist_ok=True)
    gl_environment = software_gl_environment(egl_vendor)
    with (run_dir / DISPLAY_LOG).open("w") as log:
        server, number = start_display(gl_environment, viewer_socket, glx, log)
        try:
            if number.isdecimal():
                display = f":{number}"
                pr_info("display", f"{display} (GLX {'on' if glx else 'off'}; viewer {viewer_socket})")
                status = run_app(gl_environment, run_dir, display, command, timeout)
            else:
                pr_err("Xvnc", f"exited before reporting a display ({log.name})")
                status = 1
        finally:
            server.terminate()
            server.wait()
    return status


def run_suite(suite: Path, run_dir: Path, glx: bool, egl_vendor: Path | None, suite_args: list[str]) -> int:
    """Run the test suite a Python file defines and return its exit status.

    The file's run_suite(launch, xnec2c, run_dir, suite_args) calls launch(case_dir, command, timeout) once per run;
    each launch runs its command on its own private display with this run's GL options, killing it once timeout
    seconds pass unless timeout is None.
    """
    spec = importlib.util.spec_from_file_location(suite.stem, suite)
    module = importlib.util.module_from_spec(spec)

    # Register the module before running it, as import does, so code looking its module up by name finds it
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)

    def launch(case_dir: Path, command: list[str], timeout: float | None) -> int:
        """Run one command of the suite on a private display homed in its case directory."""
        return run_on_display(case_dir, glx, egl_vendor, command, timeout)

    return module.run_suite(launch, XNEC2C, run_dir, suite_args)


def main() -> int:
    """Parse the options, run xnec2c or a test suite on private displays, and return the exit status."""
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("-r", "--run-dir", type=Path, required=True,
                        help=f"directory for {DISPLAY_LOG}, {VIEWER_SOCKET}, and the app's home, or with --suite the "
                             "parent of each run's directory; created when absent")
    parser.add_argument("-G", "--no-glx", dest="glx", action="store_false",
                        help="start the display without GLX, so OpenGL is unavailable")
    parser.add_argument("-E", "--egl-vendor", type=Path, help="glvnd EGL vendor manifest for xnec2c, eg Mesa's")
    parser.add_argument("-S", "--suite", type=Path,
                        help="Python file whose run_suite() runs a test suite, each xnec2c run on its own display")
    parser.add_argument("app_args", nargs="*", metavar="XNEC2C_ARG",
                        help="xnec2c options, or the suite's options with --suite, after --")
    args = parser.parse_args()
    if args.egl_vendor is not None and not args.egl_vendor.is_file():
        parser.error(f"--egl-vendor {args.egl_vendor}: no such manifest file")
    if args.suite is not None and not args.suite.is_file():
        parser.error(f"--suite {args.suite}: no such file")
    if args.suite is None:
        status = run_on_display(args.run_dir, args.glx, args.egl_vendor, [str(XNEC2C), *args.app_args], None)
    else:
        status = run_suite(args.suite, args.run_dir, args.glx, args.egl_vendor, args.app_args)
    return status


if __name__ == "__main__":
    raise SystemExit(main())
