#!/usr/bin/env python3
"""Check every reachable commit in a full public Git clone against its release manifest.

The shared launcher's src/recomp-launcher/tools/recomp_history.py with this game's profile."""
from shared_launcher import adopt

adopt(__name__, "recomp_history")
