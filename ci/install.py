"""Opt-in toolchain provisioning; no privilege elevation or global PATH edits."""

from __future__ import annotations

import hashlib
import os
from pathlib import Path, PurePosixPath
import platform
import shutil
import stat
import subprocess
import sys
import tempfile
import tomllib
from typing import Callable
from urllib.request import urlopen
import zipfile

from ci.toolchain import ToolchainError, msys_roots
from ci.workspace import exclusive_output, resolve_output_dir


def _status(message: str, on_status: Callable[[str], None] | None) -> None:
    if on_status:
        on_status(message)
    print(f"-- {message}", flush=True)


def _command(command: list[str], env: dict[str, str], log_dir: Path,
             description: str,
             on_status: Callable[[str], None] | None = None) -> None:
    """Run an authorized package manager; keep its output in a separate log."""
    _status(description, on_status)
    log_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(prefix="install-", suffix=".log",
                                     dir=log_dir, delete=False) as stream:
        log = Path(stream.name)
        print(f"-- Install log: {log}", flush=True)
        stream.write((subprocess.list2cmdline(command) + "\n").encode("utf-8"))
        stream.flush()
        try:
            subprocess.run(command, env=env, check=True, timeout=1800,
                           stdin=subprocess.DEVNULL, stdout=stream,
                           stderr=subprocess.STDOUT)
        except subprocess.CalledProcessError as exc:
            raise ToolchainError(
                f"{description} failed (exit {exc.returncode}); see {log}") from exc
        except subprocess.TimeoutExpired as exc:
            raise ToolchainError(
                f"{description} timed out after {exc.timeout}s; see {log}") from exc
        except OSError as exc:
            raise ToolchainError(
                f"{description} failed: {exc}; see {log}") from exc
    _status(f"{description} - done", on_status)


def _wch_rule(config: dict) -> dict[str, str] | None:
    if platform.machine().lower() not in ("x86_64", "amd64"):
        return None
    return config.get({"Linux": "wch_linux", "Windows": "wch_windows"}.get(
        platform.system(), ""))


def _wch_archive(cache: Path, rule: dict[str, str],
                 on_status: Callable[[str], None] | None = None) -> Path:
    """Download a checksummed, platform-specific WCH GCC12 archive."""
    name = "riscv-none-elf-gcc.exe" if os.name == "nt" else "riscv-none-elf-gcc"
    output = cache / rule["directory"]
    with exclusive_output(cache):
        binary = output / "bin" / name
        if binary.is_file():
            _status(f"Using cached WCH toolchain {rule['directory']}", on_status)
            return binary.parent
        if output.exists():
            raise ToolchainError(f"incomplete WCH cache: {output}")
        with tempfile.TemporaryDirectory(prefix="wch-", dir=cache) as work:
            work = Path(work)
            archive = work / "toolchain.zip"
            _status(f"Downloading {rule['directory']}.zip", on_status)
            try:
                with urlopen(rule["url"], timeout=60) as source, archive.open("wb") as out:
                    shutil.copyfileobj(source, out)
                _status("Verifying WCH toolchain SHA-256", on_status)
                with archive.open("rb") as source:
                    digest = hashlib.file_digest(source, "sha256").hexdigest()
                if digest != rule["sha256"]:
                    raise ToolchainError("WCH archive SHA256 mismatch")
                _status("Extracting WCH toolchain", on_status)
                extracted = work / "extracted"
                extracted.mkdir()
                with zipfile.ZipFile(archive) as zf:
                    for member in zf.infolist():
                        name = PurePosixPath(member.filename)
                        mode = member.external_attr >> 16
                        if (name.is_absolute() or ".." in name.parts
                                or stat.S_ISLNK(mode) or not name.parts
                                or "\\" in member.filename or ":" in member.filename):
                            raise ToolchainError("unsafe WCH archive entry")
                        target = extracted.joinpath(*name.parts)
                        zf.extract(member, extracted)
                        if not member.is_dir() and mode and os.name != "nt":
                            target.chmod(mode & 0o777)
                compilers = [p for p in extracted.rglob(binary.name)
                             if p.is_file() and p.parent.name == "bin"]
                if len(compilers) != 1:
                    raise ToolchainError("WCH archive has no unique compiler")
                compilers[0].parent.parent.rename(output)
                _status("WCH toolchain installed", on_status)
            except (OSError, zipfile.BadZipFile) as exc:
                raise ToolchainError(f"WCH installation failed: {exc}") from exc
    return binary.parent


def _python_cache(root: Path) -> Path:
    """Key private Python dependencies by the pinned inputs and interpreter."""
    digest = hashlib.sha256()
    for name in ("scripts/requirements.txt", "ci/constraints.txt"):
        digest.update((root / name).read_bytes())
    tag = f"{sys.implementation.cache_tag}-{platform.system()}-{platform.machine()}"
    digest.update(tag.encode())
    return root / "build/ci/python-deps" / digest.hexdigest()[:20]


def install_python(root: Path, env: dict[str, str], *,
                   on_status: Callable[[str], None] | None = None) -> dict[str, str]:
    """Provision constrained Python dependencies without changing site-packages."""
    destination = resolve_output_dir(root, _python_cache(root))
    cache = destination.parent
    with exclusive_output(cache):
        if not destination.is_dir():
            with tempfile.TemporaryDirectory(prefix="pip-", dir=cache) as stage:
                target = Path(stage) / "packages"
                _command([
                    sys.executable, "-m", "pip", "install",
                    "--ignore-installed", "--target", str(target),
                    "-c", str(root / "ci/constraints.txt"),
                    "-r", str(root / "scripts/requirements.txt"),
                    "coverage", "gcovr",
                ], env, resolve_output_dir(root, root / "build/ci/install-logs"),
                    "Installing Python dependencies", on_status)
                target.rename(destination)
    return cached_env(root, env)


def python_env(root: Path, env: dict[str, str]) -> dict[str, str]:
    """Expose cached Python packages without changing an isolated toolchain PATH."""
    env = env.copy()
    if not (root / "ci/toolchains.toml").is_file():
        return env
    deps = _python_cache(root)
    if deps.is_dir():
        entries = [str(deps), *env.get("PYTHONPATH", "").split(os.pathsep)]
        env["PYTHONPATH"] = os.pathsep.join(dict.fromkeys(filter(None, entries)))
    return env


def cached_env(root: Path, env: dict[str, str]) -> dict[str, str]:
    """Expose cached dependencies before compiler discovery, not after it."""
    env = python_env(root, env)
    manifest = root / "ci/toolchains.toml"
    if not manifest.is_file():
        return env
    config = tomllib.loads(manifest.read_text(encoding="utf-8"))
    rule = _wch_rule(config)
    if rule:
        bin_dir = root / "build/ci/toolchains" / rule["directory"] / "bin"
        if bin_dir.is_dir():
            entries = [*env.get("PATH", "").split(os.pathsep), str(bin_dir)]
            env["PATH"] = os.pathsep.join(dict.fromkeys(filter(None, entries)))
    return env


def install(root: Path, profile: str, env: dict[str, str], *,
            on_status: Callable[[str], None] | None = None) -> dict[str, str]:
    """Install missing tools using supported existing provisioning channels."""
    config = tomllib.loads((root / "ci/toolchains.toml").read_text(encoding="utf-8"))
    env = env.copy()
    if profile == "ch32":
        rule = _wch_rule(config)
        if not rule:
            raise ToolchainError("no WCH archive for this host; set MRX_CC_CH32")
        cache = resolve_output_dir(root, root / "build/ci/toolchains")
        directory = _wch_archive(cache, rule, on_status)
        env["PATH"] = str(directory) + os.pathsep + env.get("PATH", "")
        return env

    log_dir = resolve_output_dir(root, root / "build/ci/install-logs")
    if os.name == "nt":
        packages = config["msys2"].get(profile)
        roots = msys_roots(env)
        if not packages or not roots:
            raise ToolchainError(
                "MSYS2 not found or no automatic installation rule; "
                "install MSYS2 or specify MRX_CC_<PROFILE>")
        msys = roots[0]
        # pacman owns the installation database lock and signature checks.
        installer_env = env.copy()
        installer_env["PATH"] = str(msys / "usr/bin") + os.pathsep + env.get("PATH", "")
        command = [str(msys / "usr/bin/pacman.exe"), "-S", "--needed",
                   "--noconfirm", *packages]
        _command(command, installer_env, log_dir,
                 f"Installing {profile} toolchain (MSYS2)", on_status)
        _command([command[0], "-Q", *packages], installer_env, log_dir,
                 f"Checking {profile} packages", on_status)
        env["MSYS2_LOCATION"] = str(msys)
        return env

    packages = config["apt"].get(profile)
    apt = shutil.which("apt-get", path=env.get("PATH"))
    if packages and apt and hasattr(os, "geteuid") and os.geteuid() == 0:
        _command([apt, "install", "-y", "--no-install-recommends", *packages],
                 env, log_dir, f"Installing {profile} toolchain (apt)", on_status)
        return env
    raise ToolchainError(
        "no supported non-elevating installer; install "
        + (" ".join(packages) if packages else profile)
        + " using your package manager and rerun")
