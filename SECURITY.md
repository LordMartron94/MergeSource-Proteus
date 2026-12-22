# Security policy

## Reporting a vulnerability

Report it privately: open the
[Security tab of the repository](https://github.com/LordMartron94/MergeSource-Proteus/security)
and choose **Report a vulnerability**. Please do not open a public issue or pull
request for it.

Say which version or commit you used, what an attacker needs, what they gain,
and how to reproduce it. A small plugin or file that triggers the problem helps
most.

No response time is promised.

## Supported versions

Only the latest commit of the `public` branch is fixed.

## What counts

Read the [threat model](docs/threat-model.md) first. For example, these are
vulnerabilities:

- plugin code runs although the loader's configuration should have refused it;
- the bytes that run differ from the bytes that were checked;
- a malformed file makes the loader corrupt memory or crash.

These are documented limits of this release: a loaded plugin can do anything
the host can, and the dependency allowlist checks names only.
