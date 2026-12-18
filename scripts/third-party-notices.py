#!/usr/bin/env python3
"""Write THIRD_PARTY_NOTICES.txt: the licenses of everything DoubleCheck ships.

Needs Go, the imgui submodule and web/node_modules (npm ci); see
docs/development.md. Fails when a component has no license file.
"""
import json
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LICENSE_FILE = re.compile(r"^(licen[cs]e|copying|notice|ofl)([-._].*)?$", re.I)

MIT = """The MIT License (MIT)

{copyright}

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE."""

# npm packages under the MIT License that ship without the license file; the
# copyright lines are from their repositories.
WITHOUT_LICENSE_FILE = {
    "react-remove-scroll-bar": "Copyright (c) 2025 Anton Korzunov <thekashey@gmail.com>",
    "victory-vendor": "Copyright (c) 2015-2026 Nearform.\n\n"
                      "Copyright (c) 2016-2020 Alexey Svetliakov <https://github.com/asvetliakov>",
}

missing = []


def license_text(directory, name):
    files = sorted(f for f in Path(directory).iterdir() if f.is_file() and LICENSE_FILE.match(f.name))
    if not files:
        missing.append(name)
    return "\n\n".join(f.read_text(encoding="utf-8", errors="replace").strip() for f in files)


def go_modules():
    """Modules linked into the released server binaries."""
    modules = {}
    for goos, goarch in (("linux", "amd64"), ("linux", "arm64"), ("windows", "amd64")):
        out = subprocess.run(
            ["go", "list", "-deps", "-f", "{{with .Module}}{{if not .Main}}{{.Path}}\t{{.Version}}\t{{.Dir}}{{end}}{{end}}",
             "./cmd/doublecheck"],
            cwd=ROOT / "server", env={**os.environ, "GOOS": goos, "GOARCH": goarch, "CGO_ENABLED": "0"},
            check=True, capture_output=True, text=True).stdout
        for line in filter(None, out.splitlines()):
            path, version, directory = line.split("\t")
            modules[f"{path} {version}"] = directory
    goroot = subprocess.run(["go", "env", "GOROOT"], cwd=ROOT / "server", check=True,
                            capture_output=True, text=True).stdout.strip()
    return [("Go standard library", license_text(goroot, "Go"))] + [
        (name, license_text(directory, name)) for name, directory in sorted(modules.items())]


def npm_packages():
    """Runtime dependencies of the web console (development tools are not shipped)."""
    packages = {}
    lock = json.loads((ROOT / "web/package-lock.json").read_text())
    for location, info in lock["packages"].items():
        if not location or info.get("dev") or info.get("devOptional"):
            continue
        directory = ROOT / "web" / location
        if not directory.is_dir():
            if info.get("optional") or info.get("peer"):
                continue
            raise SystemExit(f"{location} is not installed: run npm ci in web/")
        package = location.split("node_modules/")[-1]
        packages[f"{package} {info['version']}"] = (package, directory)
    result = []
    for name, (package, directory) in sorted(packages.items()):
        copyright = WITHOUT_LICENSE_FILE.get(package)
        result.append((name, MIT.format(copyright=copyright) if copyright else license_text(directory, name)))
        # Libraries copied into the package, such as d3 in victory-vendor
        for vendored in sorted(directory.glob("lib-vendor/*")):
            if vendored.is_dir():
                vendored_name = f"{vendored.name} (in {name})"
                result.append((vendored_name, license_text(vendored, vendored_name)))
    return result


def main():
    sections = [
        ("Windows client", [
            ("Microsoft Windows classic samples: SampleV2CredentialProvider (modified)\n"
             "https://github.com/microsoft/Windows-classic-samples",
             MIT.format(copyright="Copyright (c) Microsoft Corporation")),
            ("Dear ImGui\nhttps://github.com/ocornut/imgui",
             license_text(ROOT / "RegisterUI/external/imgui", "Dear ImGui")),
        ]),
        ("Server", go_modules()),
        ("Web console", npm_packages()),
    ]
    if missing:
        raise SystemExit("No license file found for: " + ", ".join(missing))
    out = ["DoubleCheck includes the third-party components below. DoubleCheck itself is\n"
           "licensed under the GPL-3.0 (see LICENSE).\n\n"
           "Generated by scripts/third-party-notices.py; do not edit."]
    for title, components in sections:
        out.append("=" * 78 + f"\n{title}\n" + "=" * 78)
        # Components with the same license text share one entry.
        by_text = {}
        for name, text in components:
            by_text.setdefault(text.replace("\r\n", "\n"), []).append(name)
        for text, names in by_text.items():
            out.append("\n".join(names) + "\n" + "-" * 78 + "\n" + text)
    (ROOT / "THIRD_PARTY_NOTICES.txt").write_text("\n\n".join(out) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
