# Tinexus OS Signed APT Repository

The Tinexus APT repository is hosted at **`https://apt.tinexus.in/`** (GitHub
Pages from `itzabhishekgour/tinexus-apt`). No `.deb` binaries or private
signing keys are stored in the source repository or ISO.

## Suites

| Suite | Audience | Default in ISO |
|---|---|---|
| `testing` | Maintainer validation and pre-release testing | No |
| `stable` | End users (promoted from `testing` without rebuilding) | Yes |

## Archive Signing Key (Public)

- **Key ID / Fingerprint:** `103720E521A2AB0B579E6D5D6CD4D215C25100DF`
- **UID:** `Tinexus OS Archive Signing Key <tinexuscore@gmail.com>`
- **Key:** RSA 4096, expires `2028-12-24` (renewable)
- **Public keyring:** `data/apt/tinexus-archive-keyring.gpg`

## Security Trade-Off: `Valid-Until` Omitted

`tools/publish_apt_repo.sh` intentionally omits the `Valid-Until` header from
`Release` files for now.

- **Pros:** existing users do not break with `Release file expired` errors if a
  release window slips beyond 90 days.
- **Trade-off (risk):** without `Valid-Until`, APT cannot detect a **freeze or
  replay attack** where an attacker or stale mirror serves an older, validly
  signed `InRelease` file indefinitely, hiding newer security updates.
- **Mitigation later:** once release cadence is automated, enable `Valid-Until`
  (typically `+30` to `+90` days) so stale mirrors fail loudly.

## Publishing and Promoting (Maintainer Reference)

```bash
# Build versioned .debs (writes monotonic 0.1.0+YYYYMMDD.COUNT.gSHA)
bash tools/package_tinexus_debs.sh build/debs

# Publish to testing (never auto-pushes)
bash tools/publish_apt_repo.sh \
  --debs build/debs \
  --repo ../tinexus-apt \
  --suite testing \
  --key 103720E521A2AB0B579E6D5D6CD4D215C25100DF \
  --keep 3 \
  --keyring data/apt/tinexus-archive-keyring.gpg

# After VM verification, promote the exact same version to stable
bash tools/publish_apt_repo.sh \
  --promote <VERSION> \
  --repo ../tinexus-apt \
  --key 103720E521A2AB0B579E6D5D6CD4D215C25100DF
```

## One-Time Setup for Already-Installed Systems

New ISOs (once `ENABLE_TINEXUS_APT=1` is enabled) include
`tinexus-archive-keyring` pointing to **`stable`**. For an already-installed
`55d7fbb` system once `apt.tinexus.in` is live:

```bash
sudo curl -fsSL https://apt.tinexus.in/tinexus-archive-keyring.gpg \
  -o /usr/share/keyrings/tinexus-archive-keyring.gpg
gpg --show-keys --with-fingerprint /usr/share/keyrings/tinexus-archive-keyring.gpg
# Expected fingerprint: 1037 20E5 21A2 AB0B 579E  6D5D 6CD4 D215 C251 00DF

sudo tee /etc/apt/sources.list.d/tinexus.sources >/dev/null <<'EOF'
Types: deb
URIs: https://apt.tinexus.in/
Suites: stable
Components: main
Architectures: amd64
Signed-By: /usr/share/keyrings/tinexus-archive-keyring.gpg
EOF

sudo apt update
sudo apt install tinexus-archive-keyring
sudo apt upgrade
```

To track `testing` on a development machine, change `Suites: stable` to
`Suites: testing` in `/etc/apt/sources.list.d/tinexus.sources`.
