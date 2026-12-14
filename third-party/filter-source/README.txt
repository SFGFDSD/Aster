Aster filter data · separate GPLv3 component
=============================================

Upstream: AdGuard Filters / AdguardTeam and the EasyList contributors.
https://github.com/AdguardTeam/AdguardFilters
https://github.com/AdguardTeam/FiltersRegistry
https://easylist.to/pages/licence.html

Unmodified upstream text is stored in XZ (xz -dc ...txt.xz), not executed.
  https://filters.adtidy.org/ios/filters/2_optimized.txt
  AdGuard Base (Optimized) 2.5.11.60 incl. EasyList
  SHA-256 149a821f41b2914a220baf51f29a89d61b3e4c99d09f0404be30504facdb236f
  https://filters.adtidy.org/ios/filters/224.txt
  AdGuard Chinese 2.1.71.36 incl. EasyList China
  SHA-256 92892b68f10534cbb911a0b1031dfc3c6f49da5624a40441bec78cf80d1d57ef

The License line in the corresponding full lists points to:
https://github.com/AdguardTeam/AdguardFilters/blob/master/LICENSE
Use the GPLv3 option for EasyList. See COPYING. No warranty. Packaging and
restricted conversion by Aster Development, 2026-12-12; no affiliation.
The list metadata are preserved as received, not used as build dates.
The registry software and SafariConverterLib are not bundled or invoked.

Derived output is also GPLv3. It is an independent database, not a complete
AdGuard engine. tools/content_rules.py prepares JSON; tools/compile_rules.c
uses libwebkit2gtk-4.1 to compile it on the build host. The same source for
this database is under /system/browse/source inside the VM. In that folder:

  python3 -c 'import content_rules as c; from pathlib import Path; c.SOURCE=Path(".");c.build(Path("json"))'
  cc -O2 compile_rules.c $(pkg-config --cflags --libs webkit2gtk-4.1) -o prepare
  mkdir compiled
  for t in network cosmetic; do ./prepare "$PWD/compiled" "$t" "json/$t.json"; done

Match the browser ABI exactly for the binary cache. The VM uses
compiled/ContentRuleList-network and json/hiding.map. Both sets combine
both upstream lists, including cross-list exceptions in the supported subset.
The compiled cosmetic list validates the selectors at build time only. The
browser applies individual top-level USER sheets from the same selector set,
so leaving a site or pausing its hiding never needs a native CSS list reset. Unsupported syntax is not emulated. A full count including
skips is generated alongside the lists (coverage.json). No silent online update.
