# Vendored third-party code

Header-only libraries used by the standalone `skyline_core` build
(native/CMakeLists.txt), so the core unit tests and `skyline_layout_cli` build
without the engine checkout.  Do not edit them in place; replace the copy when
upgrading.

| Directory   | Upstream                                  | Version                                    | License               |
| ----------- | ----------------------------------------- | ------------------------------------------ | --------------------- |
| `rapidjson` | https://github.com/Tencent/rapidjson      | `ef3564c5c8824989393b87df25355baf35ff544b` | MIT (`license.txt`)   |
| `doctest`   | https://github.com/doctest/doctest        | 2.4.11                                     | MIT (`LICENSE.txt`)   |

`rapidjson` is the revision the pinned engine uses
(`flutter/third_party/rapidjson`), so the engine and the standalone core parse
op streams identically.  Only its `include/` tree is kept.
