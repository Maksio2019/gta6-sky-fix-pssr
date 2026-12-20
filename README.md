# GTA VI sky flash fix for PS5 Pro (PSSR)

A small payload for jailbroken PS5 Pro consoles that stops the sky flashing in GTA VI while keeping PSSR on.

It does only this one thing. It does not change FPS, resolution or any other graphics setting.

## Supported versions

| Game version | Title ID | Status |
|---|---|---|
| 01.003.001 | PPSA38500 | same patch tested on a PS5 Pro, firmware 13.60 |
| 01.002.001 | PPSA38500 | same patch tested on a PS5 Pro, firmware 13.60 |
| 01.003.001 | PPSA01547 | patch location checked in the game file, not tested on a console |
| others, including PPSA29660 | | the payload searches for the right place and changes nothing if it cannot find it |

On a base PS5 it does nothing useful, because there is no PSSR.

## How to use

1. Jailbreak the console and load kstuff and elfldr as usual.
2. Download `gta6-sky-fix-pssr.elf` from [Releases](../../releases).
3. Send it to the console on port 9021, or start it from your payload manager.
4. Start GTA VI. A notification says `GTA VI sky fix: on`.

You can also send it while the game is already running. It stays active and patches every launch of the game, so send it once after each console reboot.

To turn it off, reboot the console and do not send the payload. No game files are changed.

## What to expect

With the fix switched on and off several times in one session, the flashes were clearly fewer with it on. In later sessions there were none. A few faint flashes may still happen.

If something looks wrong, especially brightness at night or in tunnels, please open an issue with your game version, title ID and firmware.

## How it works

Every frame the game gives PSSR its own exposure texture, with option flags `1`. The payload changes the flags to `3`, which adds `kAutoExposure`. `libScePsml` then ignores the game's texture and measures exposure itself.

It is one byte in game memory:

| Game version | Address in `eboot.bin` | Change |
|---|---|---|
| 01.003.001 | `0x61f5ae3` | `01` to `03` |
| 01.002.001 | `0x62e6fc3` | `01` to `03` |

## Using it with other payloads

VI-Patch, ViceTuner and similar payloads can run next to it, as long as they do not change the same byte. If the fix is already in place, the payload says `already on` and changes nothing. If another payload switches the game from PSSR to TAA, this fix has no effect.

## Build

Needs [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk).

```bash
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make
make send PS5_HOST=<your PS5 IP>
```

## Credits

- Process and memory access based on [ViceTuner](https://github.com/HSgod/ViceTuner) by HSgod.
- `ptwalk.c` is ported from [ps5debug-NG](https://github.com/OpenSourcereR-dev/ps5debug-NG) by OpenSourcereR.
- The fix was found and written with help from Claude Code.

License: GPL-3.0.
