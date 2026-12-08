# CST-6700 Verifier v1.0.0 — Release Announcement

**Baseline verifier for the Sony A6700 (ILCE-6700, firmware v2.00).**
It tells you how many bytes — and exactly which sectors — on your camera differ from the official factory state.

**Read-only. It does not write flash and does not modify the camera.**

---

## What it does

- Lists every sector that differs from the official v2.00 baseline, down to sector numbers
- Attributes those differences to known community tooling (POWERFUL / FireHydrant / Project-Wildcard)
  and flags anything **unaccounted for**
- Produces a reproducible report for archiving, troubleshooting, or bug reporting

## What it does not do

- Does not write flash (read-only — see proof below)
- Does not roll back (the write path is unverified and locked in code)
- Does not unlock any feature
- **Makes no device-recovery guarantee** — even once write support matures, the most we can say is
  that recovery is *possible*, not assured
- Cannot restore warranty status. Whether a device is considered modified is Sony's call,
  and no local tool can change that.

---

## How to use

1. Camera on, connected over USB
2. Run `CST-6700-Verifier.exe` (or `python ui/app.py`)
3. Click **Run next batch** → **unplug/replug USB** → click again (5 batches total)
4. Click **Generate report**

CLI equivalent:

```bash
python verify_scan.py --check     # verify resources, no camera needed
python verify_scan.py --next      # run one batch
python verify_scan.py --status    # progress
python verify_scan.py --report    # diff list
```

> **Why one replug per batch:** the camera's authentication challenge is single-use per USB
> enumeration. After each payload the device stays in service mode and must be re-enumerated.
> This is a protocol constraint, not a bug.

---

## Read-only proof

Syscall set used by the scan payloads (verified via aarch64 disassembly):

| Payload | Syscalls | `pwrite64(68)` |
|---|---|---|
| `probe_baseline_ref_*.so` (scan) | 56,57,64,67,82 | **absent** |
| `probe_baseline.so` (tristate check) | 56,57,64,67,82 | **absent** |

```
56=openat  57=close  64=write  67=pread64  68=pwrite64  82=fsync
```

`O_RDWR` and `pwrite` occur **zero** times in the source, which ships with this release so you
can verify it yourself. The service-layer writes to `file 0/2` during a session are **memory
buffers**, not flash; they are restored from a pre-execution backup and read back every time.

---

## Where the baseline comes from

The reference is the **official v2.00 update package**, not anyone's guesswork:

```
Official BODYDATA.DAT  MD5 = 92cefb207c53e3ac3f00ee8b3bdb8bd2
  → unpack FDAT → partition images nflasha15 / nflasha5
  → AES-XTS (tweak = absolute sector number)
  → CRC32 → reference table embedded in the probe
```

Coverage: **313 field sectors, zero skipped** — all fall inside the official image.
Falsification check: a wrong baseline would produce near-100% mismatch. Measured: **233 of 313
match exactly**, leaving 80 genuine differences.

---

## Known limitations

| Item | Detail |
|---|---|
| Scope | Only the 313 sectors holding known feature fields — **not a full-disk scan** |
| Repeated runs | One replug per batch; if the auto-wait fails, just replug and retry |
| Rollback | Write-back and undo are **locked** (`_lib/channel.py: ALLOW_WRITE = False`) |
| Firmware | v2.00 only |
| Driver | On Windows the camera must already be bound to the WinUSB / libusb driver; no driver installer is bundled |

---

## Requirements

- Windows x64
- Source run: Python 3.11+, `pyusb`, `libusb-package`, `pycryptodome`, `PySide6-Essentials`
- The packaged exe needs no Python

---

## License

**MIT.** Third-party components retain their own licenses — see `third_party/`.

---

> This tool helps you *see* the state of your camera. It does **not** change — and cannot change —
> warranty, service, or liability determinations.
> On unbricking: we offer **methods and possibilities**, not promises.
