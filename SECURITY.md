# Security Policy

## Reporting a Vulnerability

To report a security issue, please use the GitHub Security Advisories tab to ["Open a draft security advisory"](https://github.com/SlashVibeTeam/SlashVibe_Screen/security/advisories/new). <!-- TODO(admin): enable private vulnerability reporting when the repository goes public; the link does not work until then -->

**Please do not create public issues for security-related reports.**

Please include:

- which firmware version or commit is affected, and which App version you used;
- what an attacker could do, and what they need to do it (physical access to the device, a malicious plugin, a modified host, and so on);
- steps to reproduce, or a proof of concept.

We will acknowledge your report within **72 hours** and provide a status update as we investigate.

## Disclosure

We follow a **coordinated disclosure** approach: please give us a reasonable time to release a fix before you publish details. We will credit you in the release notes if you want.

## Scope

In scope: the code in this repository, the device protocols it implements (HostLink and its framing), Recovery, and official firmware.

Out of scope for this repository: the SlashVibe App (report it in [SlashVibe_APP](https://github.com/SlashVibeTeam/SlashVibe_APP/security/advisories/new)), third-party plugins (report to the plugin's author), problems that need a modified or self-built firmware, and vulnerabilities in third-party dependencies or the prebuilt chip firmware packages with no SlashVibe-specific impact (report upstream).

## Supported Versions

We aim to support the latest official firmware.

## Other Questions

For security questions that are not vulnerability reports, contact hello@slashvibe.ai.
