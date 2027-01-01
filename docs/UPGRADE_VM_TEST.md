# VM Upgrade Test Guide: Testing Build 888 to Stable Candidate

Exact steps to verify an upgrade from testing build
`0.1.0+20261230.888.g386be38` to a locally rebuilt `stable` candidate inside
an isolated VM, **without publishing** to the live APT repository.

## Why Build 888 Needs a One-Time Manual Upgrade

Build `0.1.0+20261230.888.g386be38` ships an `AptUpgradeHelper` that invokes:

```text
/usr/bin/apt-get -o APT::Color=0 -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold upgrade -y
```

without `--with-new-pkgs`. The new `tinexus-core` adds `libnss-myhostname` to
`Depends`, and `tinexus-{compositor,desktop,apps}` pin exact `= VERSION`
dependencies on `tinexus-core`. Therefore plain `apt-get upgrade` keeps all
four runtime packages back on build `888`, while `apt upgrade` (or
`apt-get --with-new-pkgs upgrade`) installs `libnss-myhostname` and upgrades
all five packages cleanly.

## Prerequisites

- An isolated VM running Tinexus testing build `0.1.0+20261230.888.g386be38`
  with a **clean snapshot** taken before starting.
- On the build host: a clean checkout of the release candidate commit and
  `>= 5 GB` free disk space.
- Do **not** use the production APT signing key for this VM test; generate a
  throwaway GPG key in a temporary `GNUPGHOME`.

## Step 1: Build the Local `stable` Candidate (Do Not Publish)

On the build host:

```bash
export CANDIDATE_DIR="$XDG_STATE_HOME/tinexus-stable-candidate-debs"
# Fallback if XDG_STATE_HOME is unset:
: "${XDG_STATE_HOME:=$HOME/.local/state}"
CANDIDATE_DIR="$XDG_STATE_HOME/tinexus-stable-candidate-debs"

rm -rf "$CANDIDATE_DIR"
BUILD_DIR="$PWD/build/release-deb" \
STRICT_PACKAGING=1 \
REQUIRE_KEYRING=1 \
bash tools/package_tinexus_debs.sh "$CANDIDATE_DIR"

(cd "$CANDIDATE_DIR" && sha256sum *.deb > SHA256SUMS && sha256sum -c SHA256SUMS)
dpkg-deb -c "$CANDIDATE_DIR"/tinexus-archive-keyring_*.deb | grep tinexus.sources
```

**Expected output:**
- Five `.deb` files built with no `.dirty` suffix:
  `tinexus-apps`, `tinexus-archive-keyring`, `tinexus-compositor`,
  `tinexus-core`, `tinexus-desktop`.
- All five checksums report `OK`.
- Inside `tinexus-archive-keyring`, `etc/apt/sources.list.d/tinexus.sources`
  contains `Suites: stable`.

Confirm the candidate version is strictly higher than `888`:

```bash
CAND_VER=$(dpkg-deb -f "$CANDIDATE_DIR"/tinexus-core_*.deb Version)
echo "Candidate: $CAND_VER"
dpkg --compare-versions "$CAND_VER" gt "0.1.0+20261230.888.g386be38" && echo "VERSION_OK"
```

**Expected output:** `VERSION_OK`.

## Step 2: Create a Throwaway Local APT Repo (No Publish)

On the build host, using a temporary directory and temporary GPG keyring:

```bash
TEST_REPO=$(mktemp -d /tmp/tinexus-vm-apt.XXXXXX)
export GNUPGHOME=$(mktemp -d /tmp/tinexus-vm-gpg.XXXXXX)
chmod 700 "$GNUPGHOME"

gpg --batch --passphrase '' --quick-gen-key "Tinexus VM Test Key" ed25519 sign 7d
KEY_FPR=$(gpg --list-secret-keys --with-colons | awk -F: '/^fpr:/{print $10; exit}')
gpg --export "$KEY_FPR" > "$TEST_REPO/test-archive-keyring.gpg"

bash tools/publish_apt_repo.sh \
  --debs "$CANDIDATE_DIR" \
  --repo "$TEST_REPO" \
  --suite stable \
  --key "$KEY_FPR" \
  --keep 1 \
  --keyring "$TEST_REPO/test-archive-keyring.gpg"

gpg --verify "$TEST_REPO/dists/stable/InRelease"
```

**Expected output:**
- `[OK] Signed and verified suite 'stable'`.
- `gpg --verify` reports `Good signature from "Tinexus VM Test Key"`.

Serve the throwaway repo read-only over a host-only VM network (or copy
`$TEST_REPO` into `/var/tmp/tinexus-vm-apt` inside the VM and use `file://`):

```bash
python3 -m http.server 18080 --bind 127.0.0.1 --directory "$TEST_REPO"
```

*(If using `http://` over a VM port-forward, point the VM to that host address;
if copied into the VM, use `file:///var/tmp/tinexus-vm-apt`.)*

## Step 3: Verify Starting State Inside the VM

Inside the VM:

```bash
dpkg-query -W -f='${Package} ${Version}\n' 'tinexus-*' libnss-myhostname 2>&1 || true
cat /etc/apt/sources.list.d/tinexus.sources
```

**Expected output:**
- `tinexus-apps 0.1.0+20261230.888.g386be38`
- `tinexus-archive-keyring 0.1.0+20261230.888.g386be38`
- `tinexus-compositor 0.1.0+20261230.888.g386be38`
- `tinexus-core 0.1.0+20261230.888.g386be38`
- `tinexus-desktop 0.1.0+20261230.888.g386be38`
- `libnss-myhostname` is either absent or recorded so you can confirm the
  kept-back case below. (If it is already pre-installed in the VM image, note
  that `apt-get upgrade` will not hold `tinexus-core` back on that image.)

## Step 4: Point the VM at the Local Throwaway Repo

Copy `test-archive-keyring.gpg` into `/tmp/test-archive-keyring.gpg` in the VM
and configure a temporary source file (leaving production URLs unused):

```bash
sudo install -m 0644 /tmp/test-archive-keyring.gpg /usr/share/keyrings/tinexus-vm-test.gpg
sudo tee /etc/apt/sources.list.d/tinexus.sources >/dev/null <<'EOF'
Types: deb
URIs: file:///var/tmp/tinexus-vm-apt
Suites: stable
Components: main
Architectures: amd64
Signed-By: /usr/share/keyrings/tinexus-vm-test.gpg
EOF
sudo apt-get update
```

**Expected output:**
- `Get:1 file:/var/tmp/tinexus-vm-apt stable InRelease` (or `http://...`)
- No signature or `NO_PUBKEY` errors.

## Step 5: Simulate Build 888's Updater (`apt-get -s upgrade`)

```bash
sudo apt-get -s upgrade
```

**Expected output (when `libnss-myhostname` is not yet installed):**
- `The following packages have been kept back:`
  `tinexus-apps tinexus-compositor tinexus-core tinexus-desktop`
- `tinexus-archive-keyring` may appear as upgradable because it does not
  depend on `tinexus-core`.
- `0 upgraded, 0 newly installed` for the four runtime packages.

Now verify `--with-new-pkgs` / `apt` simulation:

```bash
sudo apt -s upgrade
```

**Expected output:**
- `Installing dependencies: libnss-myhostname` (if not already installed).
- `Upgrading: tinexus-apps tinexus-archive-keyring tinexus-compositor tinexus-core tinexus-desktop`.
- `0` packages kept back (among `tinexus-*`) and `0` packages removed.

## Step 6: Run the One-Time Upgrade Command

```bash
sudo apt update && sudo apt upgrade
```

Wait for `dpkg` and `postinst` scripts to finish, then confirm the installed
versions and keyring config:

```bash
dpkg-query -W -f='${Package} ${Version}\n' 'tinexus-*' libnss-myhostname
dpkg --audit
cat /etc/apt/sources.list.d/tinexus.sources
```

**Expected output:**
- All five `tinexus-*` packages report the exact candidate version `$CAND_VER`.
- `libnss-myhostname` is installed.
- `dpkg --audit` prints nothing and exits `0`.
- `tinexus.sources` matches the packaged `Suites: stable` configuration (or
  the kept local conffile if `--force-confold` was used; inspect any
  `.dpkg-dist` file in `/etc/apt/sources.list.d/`).

## Step 7: Post-Upgrade Runtime Checks

```bash
sudo udevadm verify /etc/udev/rules.d/90-tinexus-power.rules
```

**Expected output:** `1 udev rules files have been checked. Success: 1 Fail: 0`.

Log out and log back in (or reboot the VM), then verify:

```bash
journalctl -b -t tinexus-comp --no-pager | tail -n 30
journalctl -b -t tinexus-serviced --no-pager | tail -n 20
coredumpctl list --since boot 2>&1 || true
```

**Expected output:**
- `tinexus-comp` starts once cleanly with zero restart loops.
- `tinexus-serviced` runs cleanly with no `SIGCHLD` crashes.
- `coredumpctl` reports `No coredumps found.`
- In a terminal, verify `comp-ctl.sock` responds to `is_locked` (`MISS` while
  unlocked) and `Settings -> About -> Check for Updates` reports up to date
  using the updated `AptUpgradeHelper` (`--with-new-pkgs`).
- In Files, verify extracting a clean `.zip`/`.tar.gz`/`.7z` succeeds and a
  crafted archive containing `../escape` fails cleanly without extracting.

## Step 8: Cleanup & Rollback Check

1. Test rollback by restoring the VM snapshot from before Step 3 (or running
   `sudo dpkg -i <path-to-888-debs>/*.deb` and checking `dpkg --audit`).
2. On the build host, remove the throwaway repo and GPG directory:
   ```bash
   rm -rf "$TEST_REPO" "$GNUPGHOME"
   ```
3. Confirm the production APT repo repository was never modified.
