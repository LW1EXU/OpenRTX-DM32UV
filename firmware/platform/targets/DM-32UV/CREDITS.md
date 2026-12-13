<!--
SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Baofeng DM-32UV: credits

The hardware facts this target relies on (pin map, pad mux words, display
init sequence, keypad and encoder behaviour, PWM backlight, battery scale,
I2C2 timing, SPI0 data flash wiring and the data flash map) come from
RadioFoundry's `docs/spec/hardware-dm32.md`, cited in the sources as
"RF <section>". The HR_C7000 SPI master driver (`spi_hrc7000.c`) follows the
register sequence of RadioFoundry's `platform/hrc7000/ssi.c`.

RadioFoundry is distributed under the MIT license:

```
MIT License

Copyright (c) 2026 The RadioFoundry Authors (see AUTHORS)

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

RadioFoundry maintainers: Spencer Fowler N4NQV, Alan Barrow KM4BA. The full
list of authors is in RadioFoundry's `CONTRIBUTORS` file.

The emulator used to test this target before flashing is dm32uv-qemu.
