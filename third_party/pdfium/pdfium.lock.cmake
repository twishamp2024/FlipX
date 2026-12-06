# Pinned PDFium prebuilt binaries (https://github.com/bblanchon/pdfium-binaries)
#
# FlipX does not assume PDFium is installed on the system. The exact release
# below is downloaded by scripts/fetch_pdfium.(ps1|sh) and verified against the
# SHA-256 digests GitHub publishes for these immutable release assets.
#
# Upstream PDFium is Google's PDF engine (BSD-3-Clause / Apache-2.0). The
# bblanchon builds are configured with pdf_enable_v8=false and
# pdf_enable_xfa=false, so embedded PDF JavaScript can never execute.
#
# To upgrade: change FLIPX_PDFIUM_TAG and every digest, then re-run the fetch
# script for each platform and the full test-suite.

set(FLIPX_PDFIUM_TAG     "chromium/8193")
set(FLIPX_PDFIUM_VERSION "160.0.8193.0")
set(FLIPX_PDFIUM_BASE_URL
    "https://github.com/bblanchon/pdfium-binaries/releases/download/chromium/8193")

# platform-id ; archive ; sha256
set(FLIPX_PDFIUM_ASSETS
    "win-x64;pdfium-win-x64.tgz;7af887b8d1644395b5b2f536c67e58c8901e6cd5d3ae78b6d1aa94e6cb92017f"
    "win-arm64;pdfium-win-arm64.tgz;dc7a249524db527c22bf31158e9ff02374396ed2da6783d85dae7073e92d198e"
    "linux-x64;pdfium-linux-x64.tgz;36c4e0662cd8189e43a67632dc39ed895ff80d68d51213058f17cc2d186845d3"
    "linux-arm64;pdfium-linux-arm64.tgz;b1277515589da87eff56325f56cbd2cf1c7e5a0cf9ab5ef82af46f3690d36792"
    "mac-univ;pdfium-mac-univ.tgz;e40e96682bb8bd022dcde0847a7dda10520ad10c69cf9c664c0db16377d95b61"
    "mac-arm64;pdfium-mac-arm64.tgz;c300f2e27aa33b08d68ca0170491a0d99197eea932f63b817d57745d0ab22ca0"
    "mac-x64;pdfium-mac-x64.tgz;01d8ffa1fb48a26ce0a397a10f2e2190be2dafeac66342521e57c9752a4e7cf0"
)
