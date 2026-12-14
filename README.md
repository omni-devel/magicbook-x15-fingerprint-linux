# Honor MagicBook X15 (`BBR-WAX9`) — Linux Fingerprint Driver (`GXFP51A0`)

Native userspace `libfprint` driver (`spidev` + `gpiochip`, no kernel module required, works with Secure Boot) for the **Goodix `GXFP51A0`** SPI fingerprint sensor built into the power button of the **Honor MagicBook X15 (`BBR-WAX9`)**.

> [!WARNING]
> **Use with caution — AI-modified driver:**
> This driver was adapted and modified **with the help of AI** on top of upstream community work ([GodsQuantum/Huawei-Matebook-13-Linux](https://github.com/GodsQuantum/Huawei-Matebook-13-Linux) and [szlukabence/goodix-fingerprint-spi-linux](https://github.com/szlukabence/goodix-fingerprint-spi-linux)).
> - Always keep password authentication enabled as a fallback.
> - After enrolling your finger, **verify with `fprintd-verify` that other (unenrolled) fingers are strictly rejected**.
> - No firmware is ever flashed and no distro-owned `libfprint` package files are overwritten (the driver installs into `/usr/local` with one-command rollback).

> [!IMPORTANT]
> **Tested ONLY on Fedora 45 Workstation (GNOME).**
> The installer includes automatic dependency and build recipes for **Fedora/RHEL, Debian/Ubuntu, Arch/CachyOS, openSUSE, and Alpine**, as well as generic Linux (`--no-install-deps`), **but it has only been tested on real hardware on Fedora 45 Workstation**. Other distributions may require minor adjustments (e.g., PAM configuration or package names).

---

## Supported Hardware

Verify that your laptop matches before installing:

```bash
cat /sys/class/dmi/id/sys_vendor /sys/class/dmi/id/product_name
ls /sys/bus/spi/devices/
```

Expected values:
- **Model:** `HONOR` / `BBR-WAX9` (Honor MagicBook X15, Intel Comet Lake)
- **ACPI/SPI device:** `spi-GXFP51A0:00` (`\_SB_.PCI0.SPI1.FPNT` -> `/dev/spidev0.0`)
- **GPIO controller:** `INT34BB:00` (`/dev/gpiochip0`) — Reset line `264`, IRQ line `279`
- **MCU firmware:** `GF_ST411SEC_APP_14115` (STM32F411)

> Note: This is an **SPI** sensor, so it will **not** appear in `lsusb`.

---

## What Was Changed for Honor MagicBook X15 (`BBR-WAX9`)

Compared to the upstream Huawei MateBook 13 (`WRTB-WXX9`) driver:
1. **Board GPIO mapping:** IRQ line changed from `48` to **`279`** (`UART2_CTSB`) on `INT34BB:00` (with bounds check `info.lines > GX51_EXPECTED_HWIRQ`).
2. **FDT idle floor calibration:** `GOODIX_FDT_ABS` lowered from `340` to **`310`** to match `BBR-WAX9`'s idle baseline (`335–343`), fixing 10–15 s stalls where the sensor falsely thought a finger was already on the button.
3. **Local bandpass ridge normalization & texture matcher:** Replaced global 1%–99% contrast stretch in `gx_sift_extract()` with a `3×3` Gaussian denoise + `11×11` local mean/variance normalization to erase low-frequency sensor shading/vignetting. Added a coarse-to-fine bandpass ridge ZNCC + half-period (`±5 px`) peak-sharpness matcher alongside strict `FAST-9 + BRIEF + RANSAC` (`threshold=7`) and `6°`-step `POPCNT` rotation rescue.
4. **Faster SPI, matching & capture timing:** SPI bus clock increased from `1 MHz` to **`4 MHz`** (chip rated up to 10 MHz), `hamming_dist()` accelerated with 64-bit hardware `POPCNT` (`__builtin_popcountll`), trimmed inter-command and IRQ-poll sleeps, removed `GXFP_FDT_DOWN_PROOF_QA` hard-reset triggers, set `GX_VERIFY_MAX_ATTEMPTS = 1` for instant `sudo`/GNOME feedback, enabled 3-frame `RetryCaptureIMG`, and increased enrollment to 25 smooth views.
5. **Fast S3 lid-close / suspend-resume fix:** `gx_dev_resume()` completes immediately (fixing the GNOME lock-screen race where opening the lid dropped the fingerprint prompt), reuses the clean pre-sleep RAM background for short sleeps (`< 15 min`, recalibrating automatically after long overnight sleeps), and removes two redundant 1-second `g_usleep` stalls in `gx_dev_open()`.
6. **SELinux policy (Fedora/RHEL):** Bundles `selinux/fprintd-goodix-gpio.te` and installs it automatically so `fprintd_t` is allowed to access `/dev/gpiochip0` and lock `/dev/spidev0.0` under Enforcing SELinux.

---

## Installation

Clone the repository and run `./install.sh` **as your normal desktop user** (do **not** run with `sudo`; the script will invoke `sudo` only when needed for packages and system files):

```bash
git clone https://github.com/omni-devel/magicbook-x15-fingerprint-linux.git
cd magicbook-x15-fingerprint-linux
./install.sh
```

### What `./install.sh` Does
1. Installs build dependencies using your distribution's package manager (`dnf`, `apt-get`, `pacman`, `zypper`, or `apk`).
2. Builds `libfprint v1.94.100` with the `goodix51a0` driver in an isolated `/usr/local` prefix and verifies ABI compatibility with your distro's `fprintd`.
3. Installs:
   - `/usr/local/lib64/libfprint-2.so.2.0.0` (or `/usr/local/lib/...`)
   - `/etc/udev/rules.d/70-libfprint-goodix51a0-local.rules` (automatically loads `spidev` and binds `spi-GXFP51A0:00` on boot)
   - `/etc/systemd/system/fprintd.service.d/60-goodix51a0-local.conf` (scoped `LD_LIBRARY_PATH` + `DeviceAllow=char-gpiochip rw`)
   - SELinux policy module `fprintd-goodix-gpio` (automatically on SELinux systems like Fedora)
   - Helper utilities: `gxfp51a0-doctor` and optional guided enrollment UI `gxfp51a0-enroll`
4. Restarts `fprintd` and runs `gxfp51a0-doctor`.

### Distribution Notes

| Distribution | Status | Extra Notes |
| --- | --- | --- |
| **Fedora 45 Workstation** | **Tested & Working** | SELinux policy is compiled and loaded automatically. `authselect` already enables `with-fingerprint` by default. |
| **Debian / Ubuntu** | **Untested** | Uses `apt-get`. After install, enable fingerprint in PAM if needed: `sudo pam-auth-update` (enable *Fingerprint authentication*). |
| **Arch / CachyOS** | **Untested** | Uses `pacman` and builds from source into `/usr/local`. Configure PAM per the [Arch Wiki fprint guide](https://wiki.archlinux.org/title/Fprint). |
| **openSUSE** | **Untested** | Uses `zypper`. Enable fingerprint PAM if needed (`sudo pam-config --add --fprintd`). |
| **Alpine / Other** | **Untested** | Uses `apk`, or pass `--no-install-deps` after installing `gcc`, `git`, `python3`, `pkg-config`, `glib2`, `libgusb`, `cairo`, `libgudev`, `openssl`, `udev`, `pixman`, `fprintd`. |

### Useful Installer Flags
- `./install.sh --build-only` — compile and run ABI checks without modifying the system.
- `./install.sh --no-install-deps` — skip package manager step (useful when rebuilding or on unsupported distros).

---

## Enrolling & Testing Your Fingerprint

1. **GNOME:** Open **Settings → System → Users → Fingerprint Login** and complete the 25 touches.
2. **KDE Plasma:** Open **System Settings → Users → Configure Fingerprint Authentication**.
3. **Guided wizard (any desktop):**
   ```bash
   gxfp51a0-enroll
   ```
4. **Terminal:**
   ```bash
   fprintd-enroll
   fprintd-verify
   ```

> **Security check:** Run `fprintd-verify` with both your enrolled finger (should match) and a different unenrolled finger (must fail).

---

## Troubleshooting

- Run the built-in health check:
  ```bash
  gxfp51a0-doctor
  ```
- Inspect live driver logs:
  ```bash
  journalctl -u fprintd -n 50 --no-pager
  ```
- Check for SELinux denials (Fedora/RHEL):
  ```bash
  journalctl -t audit --since "10 minutes ago" | grep -i fprintd
  ```

---

## Uninstall / Rollback

Everything installed by `./install.sh` (including the `/usr/local` library, udev rule, systemd drop-in, and SELinux policy module) can be removed cleanly with one command:

```bash
sudo /var/lib/gxfp51a0-local-install/uninstall.sh
```

---

## Credits & License

This project stands on the shoulders of the open-source reverse-engineering community:
- [szlukabence/goodix-fingerprint-spi-linux](https://github.com/szlukabence/goodix-fingerprint-spi-linux) — Goodix Milan-SPI (`GXFP51A0`) wire protocol, reset polarity, `SPI_CS_HIGH`, TLS-PSK, and imaging reverse engineering.
- [GodsQuantum/Huawei-Matebook-13-Linux](https://github.com/GodsQuantum/Huawei-Matebook-13-Linux) — Native `libfprint` `goodix51a0` driver, `FAST-9 + BRIEF + RANSAC` matcher, and portable installer framework.
- `@xamelllion` — First-contact hardware discovery on `HONOR BBR-WAX9` (`spidev0.0`, IRQ line `279`).

Licensed under **GPL-2.0 / LGPL-2.1** (see [LICENSE](LICENSE) and [LICENSES.md](LICENSES.md)).
