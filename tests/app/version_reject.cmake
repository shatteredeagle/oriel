# SPDX-License-Identifier: MIT
# Helper of version_rules.cmake: exits non-zero when -DV=<version> is not accepted by oriel_version_parts.
include("${R}/cmake/OrielVersion.cmake")
oriel_version_parts("${V}" core code)
