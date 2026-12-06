# Security Policy

## Supported Versions

Security fixes are prioritized for the active main branch and the latest release of **Tinexus OS ("Aura")**:

| Version | Supported |
|---|---|
| `0.1.0` (`cleanup/public-readiness` / active development) | Yes |

## Reporting a Vulnerability

If you discover a security vulnerability in **Tinexus OS** (for example in `tinexus-lock`, `tinexus-polkit-agent`, `tinexus-comp`, `tinexus-clipd`, PAM configuration, or privilege escalation boundaries), please **do not open a public GitHub issue**.

Report it privately to the **Tinexus-HQ** security team:
- Email: `security@tinexus.org`
- GitHub Security Advisories: `https://github.com/itzabhishekgour/TinexusShell/security/advisories/new`

Please include:
1. Affected component(s) and commit hash or ISO version.
2. Clear reproduction steps or proof-of-concept.
3. Expected security boundary vs. observed behavior.

We aim to acknowledge reports within **48 hours** and coordinate remediation before public disclosure.

## Security Design Expectations

- `tinexus-lock` enforces local authentication via `pam_unix.so` (`@include common-auth`) over `wlr_session_lock_v1`.
- Sensitive clipboard selections marked with password-manager hints (`x-kde-passwordManagerHint`) are excluded from `tinexus-clipd` history.
- Privileged user and system operations delegate through `org.freedesktop.login1`, Polkit (`tinexus-polkit-agent`), or scoped PAM verification.
