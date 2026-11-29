# SlashVibe Contributor Guide

Welcome! SlashVibe is built in the open, and contributors of every level are welcome. This guide covers the SlashVibe Screen SDK. The Mac app has its own repository: [SlashVibe_APP](https://github.com/SlashVibeTeam/SlashVibe_APP).

## How to Contribute

- **Contribute code** — add features or improve existing code. Follow the conventions of the code around your change and make sure the checks pass.
- **Build an application** — start from one of the example applications and the application interface. See [Add your own application](README.md#add-your-own-application).
- **Fix bugs** — confirm the fix works and describe how you checked it.
- **Maintain issues** — help label, reproduce and sort out open issues.
- **Write documentation** — improve the README, the guides under [docs/](docs/README.md) and the component READMEs.
- **Help the community** — answer questions and share what you've built.

## Before You Start

Please read the [Code of Conduct](CODE_OF_CONDUCT.md) and the [LICENSE](LICENSE).

Security issues: please don't open a public issue. Follow [SECURITY.md](SECURITY.md).

## Setting Up Your Development Environment

Follow [Development setup](README.md#development-setup-for-coding-agents) in the README: install and activate ESP-IDF v5.5.4, then build with `python tools/firmware/build.py`. You can preview the Dashboard in the [desktop simulator](README.md#preview-dashboard-on-your-desktop) without a device.

## Getting Started

New here? Start with issues labeled `good first issue`, `help wanted` or `bug`.

For anything larger than a small fix, open an issue first so we can agree on the approach. This matters most for:

- changes to the device protocol (HostLink, HDLC framing, the shared wire codec) — the Mac app and existing devices are affected;
- changes to the partition layout, Recovery or firmware updates — a mistake here can leave a device that needs factory recovery;
- anything that changes how audio or user data is handled.

### Testing

Features without tests are considered non-existent. Add or update tests for the behavior you change, and make sure the existing checks pass:

```sh
sh tools/verify_sdk.sh
```

If your change affects the display, inputs, audio or the TX connection, also check it on a SlashVibe device. See [Verify changes](README.md#verify-changes) and [tests/README.md](tests/README.md). Say in your pull request what you ran, on which commit, and whether you tested on hardware.

### Consider Opening Your Pull Request as a Draft

If your work isn't finished, or you want to discuss an approach, open the pull request as a draft. Mark it ready for review when it is.

### Contributor Compliance with Project Terms

We require every contributor to certify that they have the right to legally contribute to our project. Contributors express this by consciously signing their commits, thereby indicating their compliance with the [LICENSE](LICENSE).

A signed commit is one where the commit message includes the following content:

```
Signed-off-by: Your Name <your.email@example.com>
```

You can generate a signed commit using:

```sh
git commit --signoff -m "Your commit message"
```

Please write commit messages, code comments and documentation in English.

### Getting Code Reviewed/Merged

1. Fork the repository and follow the [Git workflow](docs/development/git_workflow.md) to create a branch.
2. Keep each pull request focused on one change.
3. Fill in the pull request template. Include a photo, a simulator capture or a short recording for display changes.

A maintainer reviews every pull request and decides whether it is merged. Maintainers aim to review within a reasonable time; if yours is stuck, leave a comment on the pull request or the related issue.

### Other Suggestions

Talk to us before you start on a large change — open an issue or ask on [Discord](https://discord.com/invite/VXBQ4wPphY).

## Important Contribution Guidelines

### Branch Strategy

`main` is the default branch for active development — submit features, refactors, optimizations and fixes here.

## Contact Us

- [GitHub Issues](https://github.com/SlashVibeTeam/SlashVibe_Screen/issues)
- [Discord](https://discord.com/invite/VXBQ4wPphY)
