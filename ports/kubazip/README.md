# kubazip 0.3.6 archive fix

This overlay retains the kubazip 0.3.6 port selected by VVE's baseline
`8cf84605ce9764de46caeb47b9e710db9493add9`, including its patches, CMake targets,
dynamic-library handling and license. Only the source reference/checksum and port
revision change.

The upstream `v0.3.6` tag archive now has SHA-512
`5434d90ec83d0fc99a367ccf075ac3ee454eb7a3eb9e9409e0ff49827ff17df29bfb230f79dc91518cf2445c34d38e7b2790b76b8616c4fca4220b1e8553930e`,
whereas the baseline expects
`4686b2b7e626fc68e8715559b08981823e43141f61a3814d5075dc5257c51056d2259e5358ad8477e2a73c7d4b43c6bdc2cb11111d10c86ba4d832b6bccb330d`.
This stops clean dependency installs before VVE compilation.

The overlay pins the release's immutable commit
[`02f1934838db8de56aaf78f13080981fbd564d2b`](https://github.com/kuba--/zip/commit/02f1934838db8de56aaf78f13080981fbd564d2b)
and verifies that commit archive's SHA-512. On 12 December 2026, all 40 extracted
files from both current archives were byte-identical to the locally cached release
archive that matches the baseline's original checksum. The archive bytes changed;
the extracted source files did not. Checksum verification remains enabled.

The existing `overlay-ports` entry in `vcpkg-configuration.json` selects this on
every native platform, including Linux after its build-script typo is fixed. No
edits to a global vcpkg installation are needed. Review or remove this overlay
when updating VVE's vcpkg baseline to a corrected upstream port.

Copied port files: [vcpkg baseline](https://github.com/microsoft/vcpkg/tree/8cf84605ce9764de46caeb47b9e710db9493add9/ports/kubazip).
The port files use vcpkg's MIT license; see `LICENSE.vcpkg.txt`.
