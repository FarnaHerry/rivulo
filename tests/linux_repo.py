"""Exercise the built Linux packages' scripts in temporary directories without root."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import package
import publish_pages as pages


class RepositoryTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        stage = Path(tmp.name)
        deb = package.DIST / f"rivulo_{package.VERSION}_x86_64.deb"
        rpm = package.DIST / f"rivulo-{package.VERSION}-1.x86_64.rpm"
        subprocess.run(["dpkg-deb", "--raw-extract", deb, stage / "deb"], check=True)
        subprocess.run(["bash", "-eo", "pipefail", "-c",
                        'rpm2cpio "$1" | cpio -idm "./usr/share/rivulo/*"', "extract", rpm],
                       cwd=stage, check=True)
        pages.render_site(stage, stage, {}, package.VERSION, "test")
        installer = (stage / "setup-repo.sh").read_text()
        subprocess.run(["bash", "-n"], input=installer, text=True, check=True)
        cls.hooks = {}
        for manager, tree in [("apt", stage / "deb"), ("dnf", stage)]:
            payload = tree / "usr/share/rivulo/repository"
            config = (payload / "source").read_text().strip()
            if not config or config not in installer or "@BASE@" in config:
                raise AssertionError(f"{manager} configuration differs from setup-repo.sh")
            if manager == "apt" and "signed-by=/etc/apt/keyrings/rivulo.asc" not in config:
                raise AssertionError("Rivulo must use its own APT key")
            if manager == "dnf" and not {
                "gpgcheck=1", "repo_gpgcheck=1", "auto_import_local_keys=1",
                "gpgkey=file:///etc/pki/rpm-gpg/RPM-GPG-KEY-rivulo",
            }.issubset(config.splitlines()):
                raise AssertionError("Missing DNF signature checks or local key configuration")
            if (payload / "rivulo.asc").read_bytes() != pages.KEY.read_bytes():
                raise AssertionError(f"Unexpected {manager} key")
            if manager == "apt":
                hooks = [(tree / "DEBIAN" / name).read_text() for name in ("postinst", "postrm")]
            else:
                hooks = [subprocess.check_output(["rpm", "-qp", "--qf", field, rpm], text=True)
                         for field in ("%{POSTIN}", "%{POSTUN}")]
            cls.hooks[manager] = hooks, payload

    def scenarios(self):
        for manager, path, key, configure, remove in [
            ("apt", "apt/sources.list.d/rivulo.list", "apt/keyrings/rivulo.asc", "configure", "purge"),
            ("dnf", "yum.repos.d/rivulo.repo", "pki/rpm-gpg/RPM-GPG-KEY-rivulo", "1", "0"),
        ]:
            with tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                (post, cleanup), payload = self.hooks[manager]
                (root / "payload").symlink_to(payload)

                def run(script, arg):
                    script = script.replace("/usr/share/rivulo/repository", "./payload")
                    script = script.replace("/etc/", "./etc/").replace("/var/lib/", "./var/lib/")
                    subprocess.run(["sh", "-s", "--", arg], cwd=root, input=script, text=True, check=True)

                yield (root / "etc" / path, root / "etc" / key,
                       lambda: run(post, configure), lambda: run(cleanup, remove))

    def test_install_reinstall_remove(self):
        for config, key, install, remove in self.scenarios():
            install()
            key.unlink()
            install()
            self.assertIn(pages.BASE, config.read_text())
            self.assertEqual(key.read_bytes(), pages.KEY.read_bytes())
            remove()
            self.assertFalse(config.exists() or key.exists())

    def test_preserve_curl_installation(self):
        for config, key, install, remove in self.scenarios():
            config.parent.mkdir(parents=True)
            key.parent.mkdir(parents=True, exist_ok=True)
            source = pages.APT_CONFIG if config.suffix == ".list" else pages.RPM_CONFIG
            config.write_text(source + "\n")
            key.write_bytes(pages.KEY.read_bytes())
            install()
            remove()
            self.assertEqual(config.read_text(), source + "\n")
            self.assertEqual(key.read_bytes(), pages.KEY.read_bytes())

    def test_existing_source_in_another_file(self):
        for config, key, install, remove in self.scenarios():
            config.parent.mkdir(parents=True)
            other = config.with_name("local.sources" if config.suffix == ".list" else "local.repo")
            other.write_text(f"URIs: {pages.BASE}/apt" if other.suffix == ".sources" else "[rivulo]")
            install()
            self.assertFalse(config.exists() or key.exists())
            remove()
            self.assertTrue(other.exists())

    def test_preserve_local_changes_and_opt_out(self):
        for config, key, install, remove in self.scenarios():
            install()
            config.write_text("# disabled")
            install()
            self.assertEqual(config.read_text(), "# disabled")
            config.unlink()
            key.unlink()
            install()
            self.assertFalse(config.exists() or key.exists())
            remove()

    def test_never_trust_unexpected_key(self):
        for config, key, install, remove in self.scenarios():
            key.parent.mkdir(parents=True)
            key.write_text("local key")
            install()
            self.assertFalse(config.exists())
            remove()
            self.assertEqual(key.read_text(), "local key")


if __name__ == "__main__":
    unittest.main()
