#!/usr/bin/env python3
"""Build the standalone Windows launcher, the RecompLauncher ZIP and the Linux archive from reviewed source.

  python release/package.py --fetch-windows-tools     a release (dist/<version>-<digest>)
  python release/package.py --write-manifest          after a reviewed change: release/public-files.sha256
  python release/package.py --check                   verify the reviewed source without building

The shared launcher's packager, src/recomp-launcher/tools/recomp_package.py, with this game's profile (--help lists all)."""
from shared_launcher import adopt

adopt(__name__, "recomp_package")
