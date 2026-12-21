# Release status

| Firmware | Released binary | Evidence from the original tested CYD |
|---|---|---|
| Console | 0.3.3-sleep, 336000 bytes | SD installs / Run last / touch recovery; theme and complete layout; shutdown stays dark and touch wakes |
| File Server | 0.1.2-clock, 921888 bytes | Upload, download, cancel; themes and readable code; clock helper |
| Terminal Micro | 0.2.3-headroom, 1376832 bytes | B1/touch/readability; SSH shells on two LAN hosts; high-output remote TUI remains connected; SD install and Run last |
| LED Micro | 0.1.0, 306240 bytes | User confirms SD install, primary colours, brightness, on/off, flashing/alternations/speed, white flashlight, LED off on Console return and Run last starting off |
| CPZ Display | 0.1.0, 312928 bytes | Candidate — SD-installable USB-UART external display and touch back-channel (`CPZ-CYD v1`, CRC-16, raw/RLE dirty rects) for M5Stack Cardputer Zero / Raspberry Pi CM0. Native ASan/UBSan protocol and 320×240 UI tests pass. Physical Cardputer Zero acceptance remains pending. |
| Deck Micro | 0.1.0, 293760 bytes | Candidate — wired USB-Serial NDJSON macro deck for macOS/Linux with per-host SD profiles and allow-listed actions. Native ASan/UBSan protocol, profile and 320×240 UI tests pass. Physical acceptance remains pending. |

Evidence is user-observed acceptance plus private redacted-result records;
raw UART, network identities and credentials are deliberately not published.
Console sleep has no measured current/power claim. File Server's full phone
walkthrough joining a fresh LAN remains pending; browser fixtures do not prove
it. No universal keyboard, CYD clone or full xterm compatibility claim.

## Public source versus prebuilt release

The release preserves the physically accepted binaries byte-for-byte. The
public source extracts shared terminal drivers into `common/` and makes build
wrappers portable. Current shared HAL source also contains later Console sleep
support. Consequently a source rebuild is a **candidate**, not bit-identical
to the older accepted app binary. Public-layout builds and native/browser
checks are recorded in `validation.json`; new firmware changes need their own
physical acceptance before replacing accepted release packages.

Console radio tiles and Tailscale are placeholders. No native USB disk mode.
The excluded legacy app and other private apps are not part of this edition.

## Usage 0.2.0 — current early access

Renamed from Ollama Usage, adding Codex, optional OpenRouter and custom feeds.
Prepared image: 1,050,400 bytes. Current files are under `distribution/sd/firmware`.
The previous Ollama 0.1.0 package remains in its historical GitHub release/tag.

Pinned public SDK build and native ASan/UBSan model/config, feed/OpenRouter,
source UI and actual HTTP-code checks pass. Python tests exercise real HTTPS,
CA trust, bearer auth, read-only routing, stale/custom feeds and Codex's minimal
RPC. Both live Ollama endpoints and the existing-login Codex HTTPS feed passed
the actual C++ parser on the development host. Public screenshots are fixtures.
No OAuth tokens or real private files are included. OpenRouter is fixture-tested;
no account key was requested. See the app guide for the read-only host bridge.

On 16 October 2026 the user confirmed Console SD installation, Codex usage
meters and switching back to Ollama work on the tested CYD. Still pending:
Run last, instrumented MCU memory, independent reset accuracy, reconnect,
display sleep and Console return. This does not supersede the accepted binaries above. Public source
rebuilds remain candidates, not guaranteed bit-identical to the prepared image.

## LED Micro 0.1.0 — acceptance limits

Accepted 16 October 2026 by the user on the tested original CYD. The app is
separate from Console and operates offline. RGB-mixer adjustments, physical
theme switching and saved preference persistence were not separately reported;
native tests cover their models/layouts. No independent electrical, optical,
PWM timing or current measurement was taken. The prepared image checksum is
41af56faff22d0ad2625f06fa82a0abfb3c5b71345a276544dd405a7efb05512.
Source-only public layout changes affect the build wrapper, not the accepted
binary. No NVS erasure, partition change or other app update is involved.

## New releases — 17 October 2026

| Firmware | Preserved accepted image | Physical evidence and limits |
|---|---|---|
| Weather Micro | 0.1.1-stack, 1,100,288 bytes | User confirmed repaired location-search/NOW/5H workflow. UART: first frame before OTA confirmation, HTTPS search 200/results, minimum main/worker stacks 5,064/4,444 bytes, no panic in bounded captures. Multiple places, each chart, C/F/theme persistence, Console/Run last and fault cases not separately physically reported. |
| Quicknote Micro | 0.1.0, 807,408 bytes | User acceptance completed 13 October with no issues reported; native editor/storage/draft/history/font tests and prior SD readback separately pass. Full-card/removal/cold-failure matrix remains unestablished. |

Weather 0.1.0 was never a public release and is excluded. Its nested UI buffers
overflowed the main task; 0.1.1-stack moves scratch off stack, enforces 2 KiB
component frame limits and acknowledges OTA only after successful drawing.
Public source adaptations only relocate shared code/build/test paths. Never
replace accepted image bytes with public-layout rebuilds without new testing.
No device writes occurred during this publication. The development card still
needs its old Weather package replaced through a reader; this does not affect
the corrected runtime or the public packages.
