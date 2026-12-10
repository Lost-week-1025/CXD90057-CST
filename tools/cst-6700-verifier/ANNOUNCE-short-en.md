# CST-6700 Verifier v1.1.0

**Baseline verifier for Sony A6700 (ILCE-6700, FW v2.00).**
Shows how many bytes — and which sectors — differ from the official factory baseline.

**Read-only. No flash writes. No camera modification.**

### What it does
- Lists every sector differing from the official v2.00 baseline
- Attributes them to known community tools (POWERFUL / FireHydrant / Project-Wildcard), and flags anything unaccounted for
- Produces a reproducible report

### What it doesn't do
- No flash writes, no rollback (write path is unverified and locked)
- No feature unlocking
- **No device-recovery guarantee** — recovery is *possible*, never assured
- Cannot restore warranty status; that determination is Sony's

### Usage
Camera on, connected via USB → run the exe → **Run next batch** → unplug/replug USB → repeat (5 batches) → **Generate report**.

CLI: `python verify_scan.py --check | --next | --status | --report`

> One replug per batch is a protocol constraint: the auth challenge is single-use per USB enumeration.

### Read-only proof
Scan payloads use only syscalls `56,57,64,67,82` (openat/close/write/pread64/fsync).
**No `pwrite64(68)`.** `O_RDWR` and `pwrite` appear zero times in the shipped source.

### Baseline
Official `BODYDATA.DAT` (MD5 `92cefb20…`) → FDAT → partition images → AES-XTS → CRC32.
**313 field sectors, zero skipped.** A wrong baseline would give near-100% mismatch; measured 233/313 exact matches.

### Limits
313 known feature sectors only (not a full-disk scan) · v2.00 only · Windows x64 · camera must already have the WinUSB/libusb driver bound · write-back locked in code.

### License
MIT. Third-party components keep their own licenses (`third_party/`).

> This tool helps you *see* your camera's state. It does not change — and cannot change —
> warranty, service, or liability outcomes. On unbricking: methods and possibilities, not promises.
