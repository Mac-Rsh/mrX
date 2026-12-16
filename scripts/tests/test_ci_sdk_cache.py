"""SDK cache integrity, isolation, offline reuse and retry regression tests."""

from concurrent.futures import ThreadPoolExecutor
from contextlib import redirect_stdout
from io import StringIO
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from unittest.mock import patch

from ci import sdk_cache


class SDKCacheTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.cache = self.root / "cache"
        self.env = patch.dict(os.environ, {sdk_cache.CACHE_ENV: str(self.cache)})
        self.env.start()
        self.addCleanup(self.env.stop)

    def git(self, repo, *args):
        return subprocess.check_output(
            ["git", "-C", str(repo), "-c", "user.name=CI test",
             "-c", "user.email=ci@example.invalid", *args],
            text=True, stderr=subprocess.PIPE, timeout=30).strip()

    def repo(self, name="vendor"):
        repo = self.root / name
        repo.mkdir()
        self.git(repo, "init", "--quiet")
        (repo / "include/nested").mkdir(parents=True)
        (repo / "include/a.h").write_text("#define A 1\n", encoding="utf-8")
        (repo / "include/nested/b.h").write_text("#define B 2\n", encoding="utf-8")
        (repo / "include/ignored.c").write_text("ignored", encoding="utf-8")
        self.git(repo, "add", ".")
        self.git(repo, "commit", "--quiet", "-m", "initial headers")
        return repo, self.git(repo, "rev-parse", "HEAD")

    def test_materialized_cache_is_offline_and_job_private(self):
        repo, rev = self.repo()
        url = repo.as_uri()
        first = self.root / "first"
        sdk_cache.headers(first, url, rev, ("include",), recursive=True)
        self.assertTrue((first / "include/a.h").is_file())
        self.assertTrue((first / "include/nested/b.h").is_file())
        self.assertFalse((first / ".git").exists())
        self.assertFalse((first / "include/ignored.c").exists())
        (first / "include/a.h").write_text("modified job", encoding="utf-8")
        repo.rename(self.root / "offline")
        second = self.root / "second"
        with patch.object(sdk_cache, "_git", side_effect=AssertionError("network")):
            sdk_cache.headers(second, url, rev, ("include",), recursive=True)
        self.assertEqual((second / "include/a.h").read_text(encoding="utf-8"),
                         "#define A 1\n")

    def test_corruption_rebuild_and_include_key(self):
        repo, rev = self.repo()
        url = repo.as_uri()
        sdk_cache.headers(self.root / "first", url, rev, ("include",))
        slot, = self.cache.iterdir()
        (slot / "entry/headers/include/a.h").write_text("bad", encoding="utf-8")
        with patch.object(sdk_cache, "_materialize",
                          wraps=sdk_cache._materialize) as fetch:
            sdk_cache.headers(self.root / "second", url, rev, ("include",))
            fetch.assert_called_once()
        self.assertEqual((self.root / "second/include/a.h").read_text(
            encoding="utf-8"), "#define A 1\n")
        self.assertTrue(list(slot.glob("invalid-*")))
        self.assertFalse((self.root / "second/include/nested/b.h").exists())
        sdk_cache.headers(self.root / "recursive", url, rev, ("include",),
                          recursive=True)
        self.assertTrue((self.root / "recursive/include/nested/b.h").is_file())
        self.assertEqual(len(list(self.cache.iterdir())), 2)

    def test_failed_materialization_never_publishes(self):
        repo, rev = self.repo()
        with patch.object(sdk_cache, "_materialize",
                          side_effect=sdk_cache.SDKError("network unavailable")):
            with self.assertRaisesRegex(sdk_cache.SDKError, "network unavailable"):
                sdk_cache.headers(self.root / "first", repo.as_uri(), rev,
                                  ("include",))
        slot, = self.cache.iterdir()
        self.assertFalse((slot / "entry").exists())
        self.assertFalse(list(slot.glob("stage-*")))
        self.assertFalse((self.root / "first").exists())

    def test_concurrent_jobs_share_one_acquisition(self):
        repo, rev = self.repo()
        url = repo.as_uri()

        def job(name):
            sdk_cache.headers(self.root / name, url, rev, ("include",))

        with (patch.object(sdk_cache, "_materialize",
                           wraps=sdk_cache._materialize) as fetch,
              ThreadPoolExecutor(max_workers=2) as pool):
            list(pool.map(job, ("first", "second")))
            self.assertEqual(fetch.call_count, 1)
        for name in ("first", "second"):
            self.assertTrue((self.root / name / "include/a.h").is_file())

    def test_upstream_head_resolves_new_revision(self):
        repo, first = self.repo()
        url = repo.as_uri()
        sdk_cache.headers(self.root / "first", url, "HEAD", ("include",))
        (repo / "include/a.h").write_text("#define A 3\n", encoding="utf-8")
        self.git(repo, "commit", "--quiet", "-am", "update")
        self.assertNotEqual(first, self.git(repo, "rev-parse", "HEAD"))
        sdk_cache.headers(self.root / "second", url, "HEAD", ("include",))
        self.assertEqual((self.root / "second/include/a.h").read_text(
            encoding="utf-8"), "#define A 3\n")
        self.assertEqual(len(list(self.cache.iterdir())), 2)

    def test_submodule_metadata_is_available_offline(self):
        repo, _ = self.repo("cube")
        sub, sub_rev = self.repo("hal")
        path = "Drivers/HAL"
        (repo / ".gitmodules").write_text(
            f'[submodule "{path}"]\n\tpath = {path}\n\turl = {sub.as_uri()}\n',
            encoding="utf-8")
        self.git(repo, "add", ".gitmodules")
        self.git(repo, "update-index", "--add", "--cacheinfo",
                 f"160000,{sub_rev},{path}")
        self.git(repo, "commit", "--quiet", "-m", "pin HAL")
        rev = self.git(repo, "rev-parse", "HEAD")
        url = repo.as_uri()
        links = sdk_cache.headers(self.root / "first", url, rev, ("include",),
                                  submodules=(path,))
        self.assertEqual(links[path], {"url": sub.as_uri(), "revision": sub_rev})
        repo.rename(self.root / "offline")
        with patch.object(sdk_cache, "_git", side_effect=AssertionError("network")):
            again = sdk_cache.headers(self.root / "second", url, rev, ("include",),
                                      submodules=(path,))
        self.assertEqual(again, links)

    def test_retry_only_network_errors_and_preserve_ssl(self):
        transient = subprocess.CompletedProcess([], 128, "", "fatal: schannel: SSL/TLS connection failed")
        good = subprocess.CompletedProcess([], 0, "ok\n", "")
        output = StringIO()
        with (patch.object(sdk_cache.subprocess, "run",
                           side_effect=[transient, transient, good]) as command,
              patch.object(sdk_cache, "sleep") as delay,
              patch.dict(os.environ, {"GIT_SSL_NO_VERIFY": "1"}),
              redirect_stdout(output)):
            self.assertEqual(sdk_cache._git(self.root, "fetch", network=True), "ok")
        self.assertEqual(command.call_count, 3)
        self.assertEqual([call.args[0] for call in delay.call_args_list], [2, 4])
        self.assertIn("retry 2/3", output.getvalue())
        self.assertIn("retry 3/3", output.getvalue())
        self.assertIn("http.sslVerify=true", command.call_args.args[0])
        self.assertNotIn("GIT_SSL_NO_VERIFY", command.call_args.kwargs["env"])
        for message in ("fatal: certificate verification failed",
                        "fatal: repository not found"):
            result = subprocess.CompletedProcess([], 128, "", message)
            with (patch.object(sdk_cache.subprocess, "run", return_value=result) as command,
                  patch.object(sdk_cache, "sleep") as delay,
                  self.assertRaises(sdk_cache.SDKError)):
                sdk_cache._git(self.root, "fetch", network=True)
            command.assert_called_once()
            delay.assert_not_called()

    def test_retry_exhaustion_is_bounded(self):
        result = subprocess.CompletedProcess([], 128, "", "fatal: connection reset")
        with (patch.object(sdk_cache.subprocess, "run", return_value=result) as command,
              patch.object(sdk_cache, "sleep") as delay,
              self.assertRaisesRegex(sdk_cache.SDKError, "connection reset")):
            sdk_cache._git(self.root, "checkout", network=True)
        self.assertEqual(command.call_count, 3)
        self.assertEqual(delay.call_count, 2)


if __name__ == "__main__":
    unittest.main()
