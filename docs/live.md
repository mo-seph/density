# Ableton Live

Density works with any software that takes MIDI. For Ableton Live there is a remote script
that maps the prototype's banks to Live's returns, master and mixer, sends every value back so
the knobs pick up where Live is, and sends device and parameter names to the second display
over SysEx.

!!! note "The remote script is not published yet"
    The script (`IC_Density`) is part of a separate, not yet public collection of Live
    scripts. The controller side (firmware, config, protocol) is all in this repository; the
    protocol is on the [SysEx protocol](LIVE_SYSEX.md) page if you want to write your own.

The config the script expects is
[`hardware/density-proto/board/config.live.json`](https://github.com/mo-seph/density/blob/main/hardware/density-proto/board/config.live.json). The rest of this page is
[`firmware/LIVE.md`](https://github.com/mo-seph/density/blob/main/firmware/LIVE.md), included
when the site is built.

---

{%
   include-markdown "../firmware/LIVE.md"
   start="ImproControl's tests check that they do (`tests/test_density.py`)."
   rewrite-relative-urls=false
%}
