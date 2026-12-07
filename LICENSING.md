# BSDR licensing

BSDR's project license for the native combined application is **GNU GPL version 3 or later** (`GPL-3.0-or-later`). See [LICENSE](LICENSE). This describes the project's licensing intent and applicable grants; it does not establish redistribution permission for every upstream component.

## Scope and existing grants

- BSDR-specific Android application code and build glue under `android/` use the project GPL-3.0-or-later terms, except where an existing file or third-party notice specifies otherwise. The shared source snapshot retains its original notices.
- BSDR-specific files under `beta/` and `docs/`, except files with an existing different license or third-party material, are offered under GPL-3.0-or-later.
- `beta/bsdr.cpp` and `beta/rtl_input.hpp` retain their Apache-2.0 SPDX notices. Their inclusion in a GPLv3 native application does not remove their original Apache grants.
- The inherited btop source, documentation and assets outside BSDR's additions retain their original licenses, copyright notices and attribution. The former root Apache license is preserved verbatim in [LICENSES/Apache-2.0.txt](LICENSES/Apache-2.0.txt). Vendored components, including fmt, retain their own terms.
- Third-party source, notices, data and legal-review documents retain their upstream terms. This project does not relicense them or claim ownership of them.

The native integration directly links DSD-neo. Distributions of the resulting combined work must satisfy applicable GPLv3 requirements and each retained component's terms. The separate Apache-licensed frontend does not make the native decoder permissively licensed.

## Current dependencies and unresolved findings

The source versions documented for this build are:

| Dependency | Pinned revision | Declared project terms |
| --- | --- | --- |
| DSD-neo | `da40e070465cbb7cc978c4fe42cdc719e711d520` | GPL-3.0-or-later, with component-specific notices |
| mbelib-neo | `38428a648273acb8a1aac00c64e35fafefaa009f` | GPL-2.0-or-later contributions, original ISC material and other component terms |

[Retained upstream records](legal/upstream/README.md) document unresolved noncommercial BCH restrictions, Golay redistribution permission, mixed provenance, TETRA table permissions, reference-recording rights, codec patent questions and corresponding-source delivery. These records are evidence of open questions, not additional permissions. Applicability to a particular BSDR binary requires checking exactly what is linked and shipped. Merely leaving a radio mode unused does not establish that its code is excluded.

The previous blanket statement in `beta/native/THIRD-PARTY.txt` should be read with these qualifications. Neither an SPDX label nor this license selection resolves incompatible restrictions, absent permissions or patent questions. No blanket GPL-compliant redistribution claim is made for the complete dependency bundle.

## Distribution requirements

When distributing BSDR, preserve applicable copyright and attribution notices, include the relevant license texts, identify modifications, and satisfy corresponding-source obligations. Binary releases should provide the exact source and modifications, build scripts, required dependency source and any applicable installation information through a GPL-compliant delivery method. A link to a moving upstream branch is not a verified source package for a particular binary.

The local installer currently copies only selected dependency notices. It is not a complete release-compliance packager. Before publishing binary bundles, resolve relevant upstream permission/compatibility findings and audit actual bundled libraries, source delivery and notices. Test recordings require their own redistribution permission.

GPL permits commercial distribution subject to its conditions; it does not permit imposing a general noncommercial-only restriction on GPL-covered BSDR. Private development does not itself require public source publication. Recipients of distributed copies retain their applicable license rights. Software is supplied without warranty as set out in the relevant licenses.

## References

- [GNU GPLv3](https://www.gnu.org/licenses/gpl-3.0.html)
- [GNU GPL FAQ](https://www.gnu.org/licenses/gpl-faq.html)
- [Apache/GPLv3 compatibility](https://www.apache.org/licenses/GPL-compatibility.html)

Licensing documentation prepared 2026-10-31 from the local pinned source caches. This is a record of grants and known limitations, not legal clearance.
