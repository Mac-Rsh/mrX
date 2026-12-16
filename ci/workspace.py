"""Private CI source snapshots and exclusive build-output ownership."""

from collections.abc import Iterator, Sequence
from contextlib import contextmanager
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tempfile


def copy_source_tree(source: Path, destination: Path,
                     excluded: Sequence[Path] = ()) -> None:
    """Copy live tracked and non-ignored untracked files, not Git HEAD."""
    source = source.resolve()
    result = subprocess.run(
        ["git", "-C", str(source), "ls-files", "-z", "--cached",
         "--others", "--exclude-standard", "--", "."],
        check=True, capture_output=True, timeout=60,
    )
    ignored = (
        Path("platform"), Path(".platform"), Path("include/mrX/platform"),
        Path("include/mrX/mr_config.h"), Path("include/mrX/mr_hardgen.h"),
        Path(".config"), Path(".config.old"),
    )
    for name in sorted(set(result.stdout.split(b"\0")) - {b""}):
        relative = Path(os.fsdecode(name))
        path = source / relative
        if any(relative.is_relative_to(item) for item in ignored):
            continue
        if any(path.is_relative_to(item) for item in excluded):
            continue
        # Custom output directories may not be covered by .gitignore.
        if any((parent / ".ci-output.lock").is_file()
               for parent in path.parents
               if parent != source and parent.is_relative_to(source)):
            continue
        if not path.exists():
            # Tracked files may have been deleted in the working tree.
            continue
        if not path.is_file() or not path.resolve().is_relative_to(source):
            raise ValueError(f"Unsupported source entry: {path}")
        target = destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)


@contextmanager
def isolated_workspace(source: Path, *, parent: Path | None = None,
                       keep: bool = False,
                       excluded: Sequence[Path] = ()) -> Iterator[Path]:
    """Create and clean up one job's private source snapshot."""
    workspace = Path(tempfile.mkdtemp(prefix="mrx-workspace-", dir=parent))
    try:
        copy_source_tree(source, workspace, (*excluded, workspace))
        print(f"[ci] Workspace: {workspace}", flush=True)
        yield workspace
    finally:
        if keep:
            print(f"[ci] Workspace retained: {workspace}", flush=True)
        else:
            shutil.rmtree(workspace)


def resolve_output_dir(source: Path, directory: Path, *,
                       external_only: bool = False) -> Path:
    """Resolve output paths without allowing writes to source directories."""
    source = source.resolve()
    requested = Path(os.path.abspath(directory))
    resolved = requested.resolve()
    build = source / "build"
    for path in (requested, resolved):
        if source.is_relative_to(path):
            raise SystemExit(
                "[ci] ERROR: output directory must not contain source root")
        if path.is_relative_to(source) and (
                external_only or path == build
                or not path.is_relative_to(build)):
            raise SystemExit(
                f"[ci] ERROR: unsafe output directory: {path}; "
                "use a subdirectory of build/ or a dedicated external directory"
            )
    if requested.is_relative_to(source) and not resolved.is_relative_to(build):
        raise SystemExit(
            f"[ci] ERROR: output directory redirects outside build/: {requested}"
        )
    return resolved


def validate_output_contents(source: Path, directory: Path) -> None:
    """Reject unrelated external contents and unsafe links before writes."""
    if not directory.exists():
        return
    if not directory.is_dir():
        raise SystemExit(f"[ci] ERROR: output path is not a directory: {directory}")
    marker = directory / ".ci-output.lock"
    if not directory.is_relative_to(source.resolve() / "build"):
        if not marker.is_file() and any(directory.iterdir()):
            raise SystemExit(
                f"[ci] ERROR: external output directory is not empty or "
                f"previously used by CI: {directory}; choose a dedicated directory"
            )

    def walk_error(error: OSError) -> None:
        raise error

    for parent, dirs, files in os.walk(directory, onerror=walk_error):
        for name in (*dirs, *files):
            path = Path(parent) / name
            try:
                info = path.lstat()
            except FileNotFoundError:
                # An existing job may have removed a temporary entry.
                continue
            if (stat.S_ISLNK(info.st_mode)
                    or getattr(info, "st_file_attributes", 0)
                    & stat.FILE_ATTRIBUTE_REPARSE_POINT
                    or (stat.S_ISREG(info.st_mode) and info.st_nlink > 1)
                    or not (stat.S_ISDIR(info.st_mode)
                            or stat.S_ISREG(info.st_mode))):
                raise SystemExit(f"[ci] ERROR: unsafe output entry: {path}")


@contextmanager
def exclusive_output(directory: Path) -> Iterator[None]:
    """Reject concurrent writes to the same explicit build directory."""
    directory.mkdir(parents=True, exist_ok=True)
    with (directory / ".ci-output.lock").open("a+b") as lock:
        lock.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(lock.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as exc:
            raise SystemExit(
                f"[ci] ERROR: build directory is already in use: {directory}"
            ) from exc
        # Closing the handle releases the lock, even on process failure.
        yield


def invoke_job(workspace: Path, module: str,
               arguments: Sequence[str],
               env: dict[str, str] | None = None) -> int:
    """Run the job in a fresh process whose project root is the snapshot."""
    command = [
        sys.executable, "-B", "-c",
        "import importlib, sys; "
        "raise SystemExit(importlib.import_module(sys.argv[1])"
        "._run_job(sys.argv[2:]))",
        module, *arguments,
    ]
    return subprocess.run(command, cwd=workspace, env=env).returncode
