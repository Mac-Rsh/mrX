"""Materialized vendor SDK headers, verified and cached by immutable revision."""

from __future__ import annotations

from contextlib import ExitStack, contextmanager
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import subprocess
import tempfile
from time import monotonic, sleep
from typing import Iterator
import uuid

from ci.workspace import exclusive_output, resolve_output_dir


CACHE_ENV = "MRX_CI_SDK_CACHE"
ATTEMPTS = 3
REVISION = re.compile(r"[0-9a-f]{40}")
TRANSIENT = re.compile(
    r"schannel|ssl/tls|tls handshake|connection (?:reset|timed out|closed|"
    r"failed|refused)|failed to connect|could not resolve host|"
    r"operation timed out|rpc failed|early eof|remote end hung up|"
    r"http (?:429|50[0234])|returned error: (?:429|50[0234])|"
    r"http/2 stream|unexpected disconnect|"
    r"send failure|recv failure|network is unreachable",
    re.IGNORECASE,
)


class SDKError(RuntimeError):
    """A known SDK preparation failure, suitable for a concise CLI error."""


def cache_environment(root: Path, env: dict[str, str]) -> dict[str, str]:
    """Pass the original checkout's cache to a private job process."""
    env = env.copy()
    env[CACHE_ENV] = str(resolve_output_dir(root, root / "build/ci/sdk-cache"))
    return env


def _repo_name(url: str) -> str:
    return url.rstrip("/").rsplit("/", 1)[-1].removesuffix(".git")


def _progress(message: str) -> None:
    print(f"[ci] Progress: {message}", flush=True)


def _git(directory: Path, *args: str, network: bool = False) -> str:
    """Retry only potentially transient network failures; retain diagnostics."""
    env = os.environ.copy()
    env.pop("GIT_SSL_NO_VERIFY", None)
    env["GIT_TERMINAL_PROMPT"] = "0"
    command = ["git", "-c", "http.sslVerify=true", "-c", "core.longpaths=true",
               "-C", str(directory), *args]
    label = args[0]
    for attempt in range(1, ATTEMPTS + 1):
        try:
            result = subprocess.run(
                command, env=env, capture_output=True, text=True,
                encoding="utf-8", errors="replace", timeout=300 if network else 30)
        except subprocess.TimeoutExpired:
            detail = f"git {label} timed out"
            transient = network
        except OSError as exc:
            raise SDKError(f"cannot start git {label}: {exc}") from exc
        else:
            if result.returncode == 0:
                if result.stderr.strip():
                    print(result.stderr.rstrip(), flush=True)
                return result.stdout.strip()
            detail = result.stderr.strip() or result.stdout.strip() or (
                f"git exited {result.returncode}")
            transient = network and bool(TRANSIENT.search(detail))
            if "certificate" in detail.lower():
                transient = False
        print(f"[ci] SDK git {label}: {detail}", flush=True)
        if not transient or attempt == ATTEMPTS:
            lines = detail.splitlines()
            reason = next((line for line in lines if line.startswith("fatal:")),
                          lines[0])
            raise SDKError(f"git {label} failed: {reason}")
        _progress(f"SDK network error, retry {attempt + 1}/{ATTEMPTS} ({label})")
        sleep(2 ** attempt)
    raise AssertionError("unreachable")


def _revision(url: str, revision: str, work: Path) -> str:
    if revision == "HEAD":
        _progress(f"Resolving {_repo_name(url)} HEAD")
        result = _git(work, "ls-remote", url, "HEAD", network=True).split()
        revision = result[0] if result else ""
    if not REVISION.fullmatch(revision):
        raise SDKError(f"invalid SDK revision for {_repo_name(url)}: {revision}")
    return revision


def _safe_entry(path: Path, *, directory: bool) -> None:
    info = path.lstat()
    if (stat.S_ISLNK(info.st_mode)
            or getattr(info, "st_file_attributes", 0)
            & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or not (stat.S_ISDIR(info.st_mode) if directory
                    else stat.S_ISREG(info.st_mode))
            or (not directory and info.st_nlink != 1)):
        raise SDKError(f"unsafe SDK cache entry: {path}")


def _safe_relative(name: str) -> PurePosixPath:
    path = PurePosixPath(name)
    if (not name or path.is_absolute() or ".." in path.parts
            or "\\" in name or ":" in name or not path.parts):
        raise SDKError(f"unsafe SDK path: {name}")
    return path


def _inventory(tree: Path) -> dict[str, str]:
    """Hash every materialized file, rejecting links and special entries."""
    _safe_entry(tree, directory=True)
    result = {}

    def walk_error(error: OSError) -> None:
        raise error

    for parent, dirs, files in os.walk(tree, onerror=walk_error):
        base = Path(parent)
        for name in dirs:
            _safe_entry(base / name, directory=True)
        for name in files:
            path = base / name
            _safe_entry(path, directory=False)
            with path.open("rb") as stream:
                result[path.relative_to(tree).as_posix()] = (
                    hashlib.file_digest(stream, "sha256").hexdigest())
    return result


def _load(entry: Path, identity: dict) -> dict:
    """Validate exact key, complete materialized inventory and metadata."""
    _safe_entry(entry, directory=True)
    manifest = entry / "manifest.json"
    _safe_entry(manifest, directory=False)
    data = json.loads(manifest.read_text(encoding="utf-8"))
    if data["identity"] != identity:
        raise SDKError("SDK cache identity mismatch")
    files = _inventory(entry / "headers")
    if not files or files != data["files"]:
        raise SDKError("SDK cache file inventory or SHA256 mismatch")
    links = data["submodules"]
    if not isinstance(links, dict) or set(links) != set(identity["submodules"]):
        raise SDKError("SDK cache submodule metadata mismatch")
    for item in links.values():
        if (not isinstance(item, dict)
                or not isinstance(item.get("revision"), str)
                or not REVISION.fullmatch(item["revision"])
                or not isinstance(item.get("url"), str)
                or not item["url"]):
            raise SDKError("invalid cached submodule revision or URL")
    # Bind submodule metadata to the recorded manifest digest as well.
    metadata = json.dumps(links, sort_keys=True, separators=(",", ":"))
    if hashlib.sha256(metadata.encode()).hexdigest() != data["submodules_sha256"]:
        raise SDKError("SDK cache submodule metadata SHA256 mismatch")
    return links


def _materialize(stage: Path, identity: dict) -> None:
    """Fetch selected headers, verify them against the tree, then discard Git."""
    url, revision = identity["url"], identity["revision"]
    includes = identity["includes"]
    recursive = identity["recursive"]
    with tempfile.TemporaryDirectory(prefix="mrx-sdk-") as temporary:
        checkout = Path(temporary)
        print(f"Fetching SDK: {url} ({revision})", flush=True)
        _git(checkout, "init", "--quiet")
        _git(checkout, "remote", "add", "origin", url)
        _git(checkout, "fetch", "--quiet", "--depth=1", "--filter=blob:none",
             "origin", revision, network=True)
        actual = _git(checkout, "rev-parse", "FETCH_HEAD")
        if actual != revision:
            raise SDKError(f"SDK revision mismatch: expected {revision}, got {actual}")
        print(f"SDK: {url} at {actual}", flush=True)
        patterns = [f"/{path}/{'**/' if recursive else ''}*.h"
                    for path in includes]
        _git(checkout, "sparse-checkout", "set", "--no-cone", *patterns)
        print(f"Checking out SDK: {url}", flush=True)
        _git(checkout, "checkout", "--quiet", "--force", "--detach",
             "FETCH_HEAD", network=True)

        tree = stage / "headers"
        tree.mkdir()
        found = set()
        listing = _git(checkout, "ls-tree", "-r", "-z", "HEAD", "--", *includes)
        for record in listing.split("\0"):
            if not record:
                continue
            info, name = record.split("\t", 1)
            path = _safe_relative(name)
            if path.suffix != ".h":
                continue
            matches = [prefix for prefix in includes
                       if path.is_relative_to(PurePosixPath(prefix))
                       and (recursive or path.parent == PurePosixPath(prefix))]
            if not matches:
                continue
            mode, kind, _ = info.split()
            if mode not in ("100644", "100755") or kind != "blob":
                raise SDKError(f"SDK header is not a regular file: {name}")
            source = checkout.joinpath(*path.parts)
            _safe_entry(source, directory=False)
            target = tree.joinpath(*path.parts)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
            found.update(matches)
        if found != set(includes):
            raise SDKError(f"SDK header directories missing: {sorted(set(includes) - found)}")

        links = {}
        for path in identity["submodules"]:
            info = _git(checkout, "ls-tree", "HEAD", "--", path)
            fields = info.split("\t", 1)[0].split()
            if len(fields) != 3:
                raise SDKError(f"missing SDK submodule at {path}")
            mode, kind, commit = fields
            if (mode, kind) != ("160000", "commit") or not REVISION.fullmatch(commit):
                raise SDKError(f"expected SDK submodule at {path}")
            sub_url = _git(checkout, "config", "--blob", "HEAD:.gitmodules",
                           "--get", f"submodule.{path}.url", network=True)
            if not sub_url:
                raise SDKError(f"missing SDK submodule URL: {path}")
            links[path] = {"url": sub_url, "revision": commit}

        metadata = json.dumps(links, sort_keys=True, separators=(",", ":"))
        manifest = {"identity": identity, "files": _inventory(tree),
                    "submodules": links, "submodules_sha256":
                    hashlib.sha256(metadata.encode()).hexdigest()}
        (stage / "manifest.json").write_text(
            json.dumps(manifest, sort_keys=True, indent=2) + "\n",
            encoding="utf-8")


@contextmanager
def _cache_lock(directory: Path, name: str) -> Iterator[None]:
    """Wait for the same cache key, not for unrelated SDK downloads."""
    deadline = monotonic() + 900
    waiting = False
    with ExitStack() as stack:
        while True:
            try:
                stack.enter_context(exclusive_output(directory))
                break
            except SystemExit as exc:
                if monotonic() >= deadline:
                    raise SDKError(f"timed out waiting for SDK cache: {name}") from exc
                if not waiting:
                    _progress(f"Waiting for SDK cache {name}")
                    waiting = True
                sleep(1)
        yield


def headers(directory: Path, url: str, revision: str, includes: tuple[str, ...],
            *, recursive: bool = False,
            submodules: tuple[str, ...] = ()) -> dict:
    """Copy validated headers into the private job and return submodule pins."""
    directory = Path(directory)
    name = _repo_name(url)
    try:
        for path in (*includes, *submodules):
            _safe_relative(path)
        revision = _revision(url, revision, directory.parent)
        identity = {"version": 1, "url": url, "revision": revision,
                    "includes": sorted(set(includes)), "recursive": recursive,
                    "submodules": sorted(set(submodules))}
        key = hashlib.sha256(json.dumps(identity, sort_keys=True).encode()).hexdigest()
        cache = Path(os.environ.get(CACHE_ENV, directory.parent / ".sdk-cache"))
        cache.mkdir(parents=True, exist_ok=True)
        _safe_entry(cache, directory=True)
        slot = cache / key[:32]
        slot.mkdir(exist_ok=True)
        _safe_entry(slot, directory=True)
        marker = slot / ".ci-output.lock"
        if marker.exists() or marker.is_symlink():
            _safe_entry(marker, directory=False)
        entry = slot / "entry"
        with _cache_lock(slot, name):
            if entry.exists() or entry.is_symlink():
                try:
                    links = _load(entry, identity)
                except (SDKError, OSError, ValueError, TypeError, KeyError) as exc:
                    print(f"[ci] Invalid SDK cache {name}: {exc}", flush=True)
                    # Preserve the invalid entry for inspection; never follow it.
                    entry.rename(slot / f"invalid-{uuid.uuid4().hex}")
                else:
                    _progress(f"Using cached SDK {name}")
                    shutil.copytree(entry / "headers", directory)
                    return links
            _progress(f"SDK cache miss: {name}")
            with tempfile.TemporaryDirectory(prefix="stage-", dir=slot) as temp:
                stage = Path(temp) / "entry"
                stage.mkdir()
                _materialize(stage, identity)
                links = _load(stage, identity)
                stage.rename(entry)
            _progress(f"SDK cached: {name}")
            shutil.copytree(entry / "headers", directory)
            return links
    except (OSError, ValueError, TypeError, KeyError) as exc:
        raise SDKError(f"{name}: {exc}") from exc
