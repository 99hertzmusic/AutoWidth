# AutoWidth

A stereo widener that decides by itself how wide is safe, and whose mono fold-down is the dry mono, every time. Audio effect: VST3 and AU (`aufx AWid Hz99`) on macOS, VST3 on Windows. Built with [JUCE](https://juce.com) 8.

How it works (`Source/WidthEngine.h`):

- **Mid / side, and the mid is never touched.** M = (L+R)/2, S = (L-R)/2. Everything AutoWidth adds goes into the side, so (L'+R')/2 = M: the mono fold-down is the dry mono, down to float rounding (tested at about -140 dB on every source, setting and option).
- **The width bus** (Sam's method): the mid above the split, delayed by d, added to the left and polarity-flipped on the right. It cancels completely in mono. The analysis thread picks d from the mid's averaged spectrum. It looks for the delay that puts the sound's energy where the bus comes out equally loud left and right (cos 2πfd ≈ 0, counting the bus high-pass phase), so notes aren't pulled to one side and nothing combs in stereo. A gentle preference keeps d at 4-14 ms.
- **The sound's own side** above the split is raised by g, a little less in the low mids, and with HIGH END a little more in the top.
- **AUTO** solves g and k from the side/mid energy above the split, so the side reaches the AMOUNT target without passing a correlation floor (`corrFloorFor`, 0.80 at 0 % down to 0.25 at 100 %). Sounds that are already wide are left alone.
- **MONO BASS:** below the split (AUTO picks 80-160 Hz from the spectrum, or set it yourself), the side is removed. The split is linear phase: an FIR low-pass, run as a partitioned FFT convolution and subtracted from the delayed side. Above the split, each speaker's own sound is untouched. An IIR split would tilt it by about 1.5 dB in the low mids on wide mixes. Latency is constant: half the FIR plus one partition, about 11 ms.
- **ORIGINAL** plays the dry sound at matched loudness, a fair A/B. **MONO** plays the fold-down.

Free vs upgrade lives in `Source/Features.h` (`asw::gate`). Free: AMOUNT, AUTO split, MONO BASS, MONO, ORIGINAL. Upgrade: a manual split and HIGH END. The licence product id is `autowidth` (not on the server allowlist yet).

Copyright (c) 2026 99 Hertz Limited

## Licence

AutoWidth is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License version 3 (AGPLv3). See [LICENSE](LICENSE).

Third-party parts:

- **JUCE** 8, used under its AGPLv3 open-source licence. Not included in this repo.
- **TweetNaCl** (`Source/Licence/tweetnacl.c`, `tweetnacl.h`), public domain.
- **Barlow Condensed** and **Share Tech Mono** fonts (`Resources/Fonts/`), SIL Open Font License 1.1.

## Building

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target AutoWidth_VST3 AutoWidth_AU -j2
```

Tests: configure with `-DAUTOWIDTH_BUILD_TEST=ON`, then run `AUTOWIDTH_SOURCES=<folder> AutoWidthTest <outdir> [mono,width,delay,state,gate,alloc,editor,ui]`. Everything runs by default; UI snapshots go to `<outdir>`. The source WAVs aren't in the repo.
Render one file: `AutoWidthTest render <in.wav> <out.wav> <amount %> [highEnd 0/1] [monoBass 0/1]`.
Benchmark against Sam's width bus and Ozone Imager 2: `scripts/bench/bench_width.py <sources> <out> <AutoWidthTest>` (pedalboard).
