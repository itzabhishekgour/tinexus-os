---
name: Feature request
about: Propose an improvement or new capability for Tinexus OS
title: "[Feature]: "
labels: enhancement
---

## Problem Statement
Describe the user or developer problem this solves.

## Proposed Approach
Explain the architectural fit (affected daemon/app, D-Bus interface `io.tinexus.shell.*`, config impact).

## Constraints Checklist
- Core daemons remain pure C++20 without Qt dependencies.
- External process launches avoid `/bin/sh` (`system()`/`popen()`).
- Configuration writes use atomic `.tmp` -> `fsync()` -> `rename()`.
