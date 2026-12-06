#!/usr/bin/env python3
"""Enforce required image packages without executing apt or accessing hardware.

plan selects available reference packages plus ALL required packages; missing
requirements are errors. verify checks a target dpkg-query TSV and records exact
installed versions. Neither operation certifies the runtime GPU renderer.
"""
import argparse
import json
from pathlib import Path
import re
import sys


def names(path):
    result = []
    seen = set()
    for line in Path(path).read_text().splitlines():
        name = line.split("#", 1)[0].strip()
        if not name:
            continue
        if not re.fullmatch(r"[a-z0-9][a-z0-9+.-]+", name):
            raise ValueError(f"invalid package name in {path}: {name!r}")
        if name not in seen:
            result.append(name)
            seen.add(name)
    if not result:
        raise ValueError(f"empty package list: {path}")
    return result


def select_packages(reference, required, available):
    available = set(available)
    missing = sorted(set(required) - available)
    if missing:
        raise ValueError("required image packages unavailable: " + ", ".join(missing))
    return sorted((set(reference) & available) | set(required))


def installed_packages(required, text, architecture):
    records = {}
    for line in text.splitlines():
        fields = line.split("\t")
        if len(fields) != 4:
            raise ValueError("malformed dpkg-query record (expected four TSV fields)")
        binary, status, version, arch = fields
        name = binary.split(":", 1)[0]
        if name not in required:
            continue
        if name in records:
            raise ValueError(f"ambiguous installed package: {name}")
        if status != "ii " or not version or arch not in (architecture, "all"):
            raise ValueError(f"required package not installed for {architecture}: {name} "
                             f"(status={status!r}, arch={arch!r})")
        records[name] = {"package": name, "version": version, "architecture": arch}
    missing = sorted(set(required) - records.keys())
    if missing:
        raise ValueError("required packages missing after install: " + ", ".join(missing))
    return [records[name] for name in sorted(records)]


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    plan = commands.add_parser("plan")
    plan.add_argument("--reference", required=True)
    plan.add_argument("--required", required=True, action="append")
    plan.add_argument("--available", required=True)
    plan.add_argument("--output", required=True)
    verify = commands.add_parser("verify")
    verify.add_argument("--required", required=True, action="append")
    verify.add_argument("--installed", required=True)
    verify.add_argument("--architecture", default="arm64")
    verify.add_argument("--manifest", required=True)
    args = parser.parse_args(argv)
    try:
        required = sorted({name for path in args.required for name in names(path)})
        if args.command == "plan":
            selected = select_packages(names(args.reference), required, names(args.available))
            Path(args.output).write_text("\n".join(selected) + "\n")
        else:
            packages = installed_packages(required, Path(args.installed).read_text(),
                                          args.architecture)
            manifest = {"schema_version": 1, "target_architecture": args.architecture,
                        "scope": "required packages installed; runtime rendering untested",
                        "packages": packages}
            Path(args.manifest).write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
    except (OSError, ValueError) as error:
        print(f"image package check FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
