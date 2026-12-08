# Third-party licenses

DarwinTV does not vendor third-party source trees. The table records the upstreams it
fetches, patches, references, or ports code from; the licence of a ported patch is
reproduced below the table.

| Upstream | License | How it is used |
|---|---|---|
| [apple-oss-distributions/xnu](https://github.com/apple-oss-distributions/xnu) | APSL-2.0 | Fetched at a pinned tag; `patches/` are applied to it |
| [tansanrao/xnu](https://github.com/tansanrao/xnu) | XNU is APSL-2.0; the port commits of the `xnu-on-pi` branch state no licence | Research reference for non-Apple arm64, GICv2 and timer work; no code is copied |
| [tansanrao/xnu-on-pi](https://github.com/tansanrao/xnu-on-pi) | No explicit license | Design reference only; no code is copied |
| [dipa-studio/ios-sweet](https://github.com/dipa-studio/ios-sweet) | MIT (`LICENSE`, Copyright (c) 2026 dipa-studio; corrected 2026-12-06, this table said none) | Same XNU tag as here. Its kernel patches are ported into `patches/` from `0035`, each with its upstream number and notice (ADR 0010), and each has a row in the provenance table of `patches/README.md`; the first is `0036`, from its `0014-sweet-kernel-hmac-prng.patch` (text below) |
| [oosexgang/hakios-xnu-kernel](https://github.com/oosexgang/hakios-xnu-kernel) | MIT for its own work, APSL-2.0 for what extends XNU or comes from HakiOS's userland (`NOTICE.md`) | Research reference for loader, drivers, bench tooling and userland bring-up. Code ported at `e72c3ed`: the AIR front end and `libdtv-air` in `tools/gpu/air/` (MIT, licence below) and the Metal device in `tools/gpu/metal/` (APSL-2.0); each file keeps its copyright line, and `tools/gpu/air/README.md` lists what was changed |
| [UniXNU/UniXNU](https://github.com/UniXNU/UniXNU) | BSD-2-Clause-Patent (`LICENSE`) | Research reference for the UEFI road and for the prelinking of Apple's kexts; no code of its own is copied. Two kernel patches of its kit `kits/XnuPrelink` are ported into `patches/` as `0037` and `0038` (ADR 0011, gate B0) |
| [UniXNU/XnuPrelink](https://github.com/UniXNU/XnuPrelink) | BSD-2-Clause-Patent (`LICENSE`) | The kit of UniXNU, its submodule `kits/XnuPrelink`: it prelinks the kexts of a kernelcache into a kernel built from source. Its two kernel patches are ported into `patches/` as `0037` and `0038`, each with its upstream name and notice (ADR 0010, point 4), and each has a row in the provenance table of `patches/README.md` (text below) |
| [Inokinoki/xnu-bcm2711-hackintosh](https://github.com/Inokinoki/xnu-bcm2711-hackintosh) | Apache-2.0 | Research reference on the same XNU tag; no code is copied |
| [Mesa](https://gitlab.freedesktop.org/mesa/mesa) | MIT | Fetched by `scripts/fetch-mesa.sh`, never committed; the patches in `tools/gpu/mesa-patches/` are applied to it and are MIT as Mesa |
| [Raspberry Pi Linux](https://github.com/raspberrypi/linux) | GPL-2.0 | Device-tree facts and hardware addresses; no code is copied |
| [Raspberry Pi documentation](https://www.raspberrypi.com/documentation/) | CC BY-SA 4.0 / custom | Hardware and boot-flow reference |

## dipa-studio/ios-sweet

The `LICENSE` of the repository at `45263be`, as it is:

```text
MIT License

Copyright (c) 2026 dipa-studio

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## oosexgang/hakios-xnu-kernel

The MIT licence of the repository at `e72c3ed` (`LICENSES/preferred/MIT`), as it is; the files
ported into `tools/gpu/air/` carry it with the line `Copyright © 2026 HakiOS contributors`:

```text
MIT License

Copyright (c) 2026 the hakios-arm64e-renoir contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

## UniXNU/XnuPrelink

The `LICENSE` of the kit at `34c8064`, the submodule `kits/XnuPrelink` of
`UniXNU/UniXNU` at `f383c9f`, as it is:

```text
Copyright (c) 2026, UniXNU contributors. All rights reserved.

SPDX-License-Identifier: BSD-2-Clause-Patent

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

1. Redistributions of source code must retain the above copyright notice,
   this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

Subject to the terms and conditions of this license, each copyright holder
and contributor hereby grants to those receiving rights under this license
a perpetual, worldwide, non-exclusive, no-charge, royalty-free, irrevocable
(except for failure to satisfy the conditions of this license) patent
license to make, have made, use, offer to sell, sell, import, and otherwise
transfer this software, where such license applies only to those patent
claims, already acquired or hereafter acquired, licensable by such copyright
holder or contributor that are necessarily infringed by:

(a) their Contribution(s) (the licensed copyrights of copyright holders and
    non-copyrightable additions of contributors, in source or binary form)
    alone; or

(b) combination of their Contribution(s) with the work of authorship to
    which such Contribution(s) was added by such copyright holder or
    contributor, if, at the time the Contribution is added, such addition
    causes such combination to be necessarily infringed. The patent license
    shall not apply to any other combinations which include the
    Contribution.

Except as expressly stated above, no rights or licenses from any copyright
holder or contributor is granted under this license, whether expressly, by
implication, estoppel or otherwise.

DISCLAIMER

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDERS OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```

If you believe a file is missing an attribution, open an issue and it will be
fixed.
