"""Discover, validate and isolate CI toolchains without changing global PATH."""

from __future__ import annotations

from dataclasses import dataclass
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import tempfile


class ToolchainError(RuntimeError):
    """A missing or unusable compiler or runtime."""


@dataclass(frozen=True)
class Toolchain:
    """A validated compiler and the environment needed to run it."""

    compiler: str
    linker: str | None
    machine: str
    env: dict[str, str]


NAMES = {
    "win64": ("gcc", "x86_64-w64-mingw32-gcc"),
    "win32": ("gcc", "i686-w64-mingw32-gcc"),
    "sanitize": ("clang",),
    "arm-none-eabi": ("arm-none-eabi-gcc",),
    "riscv32": ("riscv64-unknown-elf-gcc", "riscv32-unknown-elf-gcc"),
    "ch32": ("riscv-none-elf-gcc", "riscv-wch-elf-gcc",
             "riscv32-wch-elf-gcc"),
    "native": ("gcc",),
}
MSYS_PROFILES = {
    "win64": ("ucrt64", "mingw64"),
    "win32": ("mingw32",),
    "sanitize": ("clang64",),
    "arm-none-eabi": ("ucrt64", "clang64"),
    "riscv32": ("ucrt64", "clang64"),
    "ch32": (),
    "native": ("ucrt64", "mingw64"),
}


def suppress_windows_dialogs() -> None:
    """Make loader/crash failures return exit codes, not modal dialogs."""
    if os.name == "nt":
        import ctypes
        kernel = ctypes.windll.kernel32
        kernel.SetErrorMode(kernel.GetErrorMode() | 0x0001 | 0x0002 | 0x8000)


def compiler_matches(machine: str, profile: str) -> bool:
    """Validate the compiler's reported target architecture."""
    machine = machine.lower()
    if profile in ("win64", "sanitize") or (
            profile == "native" and os.name == "nt"):
        return machine.startswith("x86_64-") and (
            "mingw" in machine or machine.endswith("-windows-gnu"))
    if profile == "win32":
        return re.match(r"i[3-6]86-", machine) is not None and "mingw" in machine
    if profile == "arm-none-eabi":
        return machine.startswith("arm-") and "eabi" in machine
    if profile == "ch32":
        return machine.startswith(("riscv-", "riscv32-", "riscv64-")) and "elf" in machine
    if profile == "riscv32":
        return machine.startswith(("riscv32-", "riscv64-")) and "elf" in machine
    arch = platform.machine().lower()
    aliases = {"amd64": "x86_64", "arm64": "aarch64"}
    return machine.startswith(aliases.get(arch, arch) + "-") and (
        ("linux" in machine and platform.system() == "Linux")
        or ("darwin" in machine and platform.system() == "Darwin"))


def msys_roots(env: dict[str, str]) -> list[Path]:
    """Discover existing MSYS2 roots, with a conventional fallback."""
    if os.name != "nt":
        return []
    roots = [Path(env[key]) for key in ("MSYS2_LOCATION", "MSYS2_ROOT")
             if env.get(key)]
    for entry in env.get("PATH", "").split(os.pathsep):
        if entry:
            path = Path(entry)
            if path.name.lower() == "bin" and path.parent.name.lower() in (
                    "usr", "ucrt64", "mingw32", "mingw64", "clang64"):
                roots.append(path.parent.parent)
    roots.append(Path(env.get("SystemDrive", "C:") + "/msys64"))
    return list(dict.fromkeys(root.resolve() for root in roots
                              if (root / "usr/bin/pacman.exe").is_file()))


def requested_compiler(profile: str, explicit: str | None,
                       env: dict[str, str]) -> str | None:
    """Resolve strict overrides before switching to a private working directory."""
    selected = explicit or env.get("MRX_CC_" + profile.upper().replace("-", "_"))
    if not selected:
        return None
    found = shutil.which(selected, path=env.get("PATH"))
    if not found:
        raise ToolchainError(f"{profile}: requested compiler not found: {selected}")
    return str(Path(found).resolve())


def candidates(profile: str, explicit: str | None,
               env: dict[str, str]) -> list[str]:
    """Use an explicit compiler, profile override, PATH, then MSYS2 roots."""
    try:
        selected = requested_compiler(profile, explicit, env)
    except ToolchainError:
        return []
    if selected:
        return [selected]
    result = []
    for entry in env.get("PATH", "").split(os.pathsep):
        if entry:
            for name in NAMES[profile]:
                found = shutil.which(name, path=entry)
                if found:
                    result.append(found)
    for root in msys_roots(env):
        for subsystem in MSYS_PROFILES[profile]:
            for name in NAMES[profile]:
                found = shutil.which(name, path=str(root / subsystem / "bin"))
                if found:
                    result.append(found)
    return list(dict.fromkeys(str(Path(path).resolve()) for path in result))


def isolated_env(compiler: str, base: dict[str, str] | None = None
                 ) -> dict[str, str]:
    """Keep general utilities but remove conflicting Windows compiler bins."""
    env = dict(os.environ if base is None else base)
    chosen = Path(compiler).resolve().parent
    paths = [str(chosen)]
    for entry in env.get("PATH", "").split(os.pathsep):
        if not entry:
            continue
        directory = Path(entry).resolve()
        if directory == chosen:
            continue
        if os.name == "nt" and any(
            (directory / name).is_file() for name in (
                "gcc.exe", "clang.exe", "arm-none-eabi-gcc.exe",
                "riscv64-unknown-elf-gcc.exe", "riscv-none-elf-gcc.exe",
                "libwinpthread-1.dll", "libgcc_s_seh-1.dll",
                "libgcc_s_dw2-1.dll", "libstdc++-6.dll",
                "libclang_rt.asan_dynamic-x86_64.dll",
            )
        ):
            continue
        paths.append(str(directory))
    env["PATH"] = os.pathsep.join(dict.fromkeys(paths))
    for name in ("GCC_EXEC_PREFIX", "COMPILER_PATH", "LIBRARY_PATH",
                 "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH"):
        env.pop(name, None)
    return env


def exit_description(code: int) -> str:
    """Decode common Windows loader errors for terminal diagnostics."""
    labels = {
        0xC0000135: "required DLL not found",
        0xC000007B: "invalid image format (possible DLL architecture mismatch)",
        0xC0000139: "DLL entry point not found",
        0xC0000142: "DLL initialization failed",
    }
    value = code & 0xffffffff
    return f"0x{value:08X}: {labels[value]}" if value in labels else str(code)


def _probe(command: list[str], env: dict[str, str], cwd: Path) -> str:
    """Run a bounded toolchain probe, preserving useful failure details."""
    try:
        result = subprocess.run(command, cwd=cwd, env=env, text=True,
                                capture_output=True, timeout=45,
                                errors="replace")
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise ToolchainError(f"{command[0]}: {exc}") from exc
    if result.returncode:
        detail = (result.stderr or result.stdout).strip()
        raise ToolchainError(
            f"{Path(command[0]).name}: {exit_description(result.returncode)}"
            + (f": {detail}" if detail else ""))
    return result.stdout.strip()


def _validate(compiler: str, profile: str, env: dict[str, str],
              *, pthread: bool, require_linker: bool) -> tuple[str, str | None]:
    """Check target and compile a small representative program."""
    with tempfile.TemporaryDirectory(prefix="mrx-cc-probe-") as directory:
        cwd = Path(directory)
        machine = _probe([compiler, "-dumpmachine"], env, cwd)
        if not compiler_matches(machine, profile):
            raise ToolchainError(f"target {machine!r} does not match {profile}")
        linker = None
        flags: list[str] = []
        host = profile in ("win64", "win32", "sanitize", "native")
        if profile == "sanitize":
            if not shutil.which("ld.lld", path=str(Path(compiler).parent)):
                raise ToolchainError("missing companion LLD")
            flags.extend(("-fuse-ld=lld", "-fsanitize=address,undefined"))
        elif require_linker and host:
            ld = _probe([compiler, "-print-prog-name=ld"], env, cwd)
            linker = shutil.which(ld, path=env["PATH"])
            if not linker:
                raise ToolchainError("missing companion GNU ld")
        src = cwd / "probe.c"
        if host:
            use_threads = pthread and profile != "native"
            code = (
                "#include <pthread.h>\n"
                "static void *worker(void *p) { return p; }\n"
                "int main(void) { pthread_t t; "
                "if(pthread_create(&t,0,worker,0)) return 1; "
                "return pthread_join(t,0); }\n"
                if use_threads else "int main(void) { return 0; }\n"
            )
            if use_threads:
                flags.append("-lpthread")
            src.write_text(code, encoding="utf-8")
            output = cwd / "probe.exe"
            _probe([compiler, str(src), *flags, "-o", str(output)], env, cwd)
            _probe([str(output)], env, cwd)
        else:
            src.write_text("#include <stdint.h>\nuint32_t probe(void) { return 0; }\n",
                           encoding="utf-8")
            if profile == "arm-none-eabi":
                flags.extend(("-mcpu=cortex-m4", "-mthumb", "-mfloat-abi=soft"))
            elif profile == "riscv32":
                flags.extend(("-march=rv32imac", "-mabi=ilp32"))
                picolibc = Path("/usr/lib/picolibc/riscv64-unknown-elf/include")
                if picolibc.is_dir():
                    flags.extend(("-isystem", str(picolibc)))
            else:
                src.write_text(
                    'void probe(void) __attribute__((interrupt("WCH-Interrupt-fast")));\n'
                    'void probe(void) {}\n', encoding="utf-8")
                for arch, abi in (("rv32ec", "ilp32e"),
                                  ("rv32imac", "ilp32"),
                                  ("rv32imafc", "ilp32f")):
                    _probe([compiler, f"-march={arch}_zicsr_zifencei",
                            f"-mabi={abi}", "-Werror=attributes",
                            "-c", str(src), "-o", str(cwd / "probe.o")],
                           env, cwd)
                return machine, linker
            _probe([compiler, *flags, "-c", str(src), "-o", str(cwd / "probe.o")],
                   env, cwd)
            _probe([compiler, *flags, "-nostdlib", str(cwd / "probe.o"),
                    "-Wl,-e,probe", "-lgcc", "-o", str(cwd / "probe.elf")],
                   env, cwd)
    return machine, linker


def discover(profile: str, explicit: str | None = None, *,
             base: dict[str, str] | None = None, pthread: bool = True,
             require_linker: bool = True) -> Toolchain:
    """Return the first fully validated candidate; explicit overrides are strict."""
    suppress_windows_dialogs()
    base = dict(os.environ if base is None else base)
    rejected = []
    for compiler in candidates(profile, explicit, base):
        env = isolated_env(compiler, base)
        try:
            machine, linker = _validate(
                compiler, profile, env, pthread=pthread,
                require_linker=require_linker)
        except ToolchainError as exc:
            rejected.append(f"{compiler}: {exc}")
            continue
        return Toolchain(compiler, linker, machine, env)
    hint = "MRX_CC_" + profile.upper().replace("-", "_")
    detail = "; ".join(rejected) or "no compiler candidate found"
    raise ToolchainError(f"{profile}: {detail}; use --cc or {hint}")
