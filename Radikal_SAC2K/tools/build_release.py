"""Build the installable Radikal_SAC2K ZIP and its SHA-256 manifest.

Usage: python3 build_release.py

Reads SCRIPT_VERSION from Radikal_SAC2K/Radikal_SAC2K.py and writes
releases/Radikal_SAC2K_v<version>.zip plus releases/SHA256SUMS.txt. File
timestamps and order are fixed, so rebuilding the same source gives the same
hash. The ZIP contains one folder, Radikal_SAC2K, to unzip into Remote Scripts.
"""
import hashlib
import os
import re
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PACKAGE = "Radikal_SAC2K"
RELEASES = os.path.join(ROOT, "releases")
FIXED_TIME = (2026, 1, 1, 0, 0, 0)


def sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        digest.update(handle.read())
    return digest.hexdigest()


def main():
    source_dir = os.path.join(ROOT, PACKAGE)
    with open(os.path.join(source_dir, PACKAGE + ".py")) as handle:
        version = re.search(r'^SCRIPT_VERSION = "([^"]+)"', handle.read(), re.M).group(1)

    files = sorted(name for name in os.listdir(source_dir) if name.endswith(".py"))
    zip_name = "%s_v%s.zip" % (PACKAGE, version)
    zip_path = os.path.join(RELEASES, zip_name)
    os.makedirs(RELEASES, exist_ok=True)
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as archive:
        for name in files:
            info = zipfile.ZipInfo("%s/%s" % (PACKAGE, name), FIXED_TIME)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            with open(os.path.join(source_dir, name), "rb") as handle:
                archive.writestr(info, handle.read())

    with zipfile.ZipFile(zip_path) as archive:
        assert archive.testzip() is None

    manifest = os.path.join(RELEASES, "SHA256SUMS.txt")
    entries = {}
    if os.path.exists(manifest):
        with open(manifest) as handle:
            for line in handle:
                if line.strip():
                    digest, name = line.split(None, 1)
                    entries[name.strip()] = digest
    entries[zip_name] = sha256(zip_path)
    with open(manifest, "w") as handle:
        for name in sorted(entries):
            handle.write("%s  %s\n" % (entries[name], name))

    print("%s  %s" % (entries[zip_name], zip_name))


if __name__ == "__main__":
    main()
