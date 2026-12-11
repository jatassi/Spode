# VC++ 2008 SP1 under Wine

Spore was built with Visual C++ 2008 SP1, `cl` 15.00.30729.01. Spode keeps a copy of that
compiler for two private uses: building the read-only behavioral reference
([rival-projects.md](../research/rival-projects.md)) and answering codegen questions. Spode
itself is built with GCC and Clang and does not depend on it.

The compiler remains under Microsoft's license terms. The installer and the extracted
toolchain never go in this repository. The setup script lives in the private repository
`jatassi/spode-private` under `toolchain/vc9/`.

## Source

Microsoft's free "Visual C++ Compiler for Python 2.7" package carries the same compiler
build. Microsoft retired the download, so the script fetches the Wayback Machine capture of
the original download.microsoft.com URL, or an archive.org copy of the same file if the
Wayback Machine is unreachable.

| | |
| --- | --- |
| File | `VCForPython27.msi`, 87,891,968 bytes |
| SHA-256 | `070474db76a2e625513a5835df4595df9324d820f9cc97eab2a596dcbc2f5cbf` |
| Authenticode | Valid on Windows (`Get-AuthenticodeSignature`), 2026-12-11 |
| Signer | Microsoft Corporation, certificate thumbprint `67B1757863E3EFF760EA9EBB02849AF07D3A8080` |
| Chain | Microsoft Code Signing PCA, then Microsoft Root Certificate Authority |

The script pins the SHA-256 and extracts nothing if it differs.

## Setup

On Ubuntu 24.04, as root, from a checkout of `spode-private`:

```
toolchain/vc9/setup.sh
/opt/vc9/cl /nologo /O2 /c foo.cpp
```

The script installs `msitools` (and Wine 11 from WineHQ if it is missing), unpacks the MSI
with `msiextract` to `/opt/vc9`, creates a separate Wine prefix and adds `cl`, `link`, `lib`
and `ml` wrappers that set `INCLUDE` and `LIB`. No installer is run, and no display is
needed.

## Verified

Wine 11.0 on Ubuntu 24.04, 2026-12-11, in two places: under WSL2 on the PC, and in a cloud
session where the script installed Wine and the toolchain from scratch. The banners below
are from the cloud session:

```
$ /opt/vc9/cl
Microsoft (R) 32-bit C/C++ Optimizing Compiler Version 15.00.30729.01 for 80x86
$ /opt/vc9/link
Microsoft (R) Incremental Linker Version 9.00.30729.01
$ /opt/vc9/lib
Microsoft (R) Library Manager Version 9.00.30729.01
$ /opt/vc9/ml /?
Microsoft (R) Macro Assembler Version 9.00.30729.01
```

Also in the cloud session: a C++ sample using `<vector>` and `printf` compiles with
`/O2 /EHsc /MT`, links and runs under Wine, printing
`_MSC_FULL_VER=150030729 _MSC_BUILD=1`. `lib` builds a static library from the sample's
object file, and `ml` assembles a small MASM source to an object file.

### Network

The script needs `dl.winehq.org` (Wine packages) and a source for the MSI. In the cloud
session `dl.winehq.org` worked, but every connection to `web.archive.org` was reset during
the TLS handshake, so the Wayback Machine capture could not be fetched. The script now
falls back to the archive.org item `vcfor-python-27`
(`https://archive.org/download/vcfor-python-27/VCForPython27.msi`), which serves a file
with the same size and the pinned SHA-256. The hash check is the same for both sources.

## Not installed

`cl` 13.10.3077 from the Visual C++ Toolkit 2003, which built the Havok and RenderWare
library code in Spore. Add it only if a codegen question in that code needs it.
