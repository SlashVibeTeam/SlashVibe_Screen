# Git development, upstream updates, and pull requests

Use `main` to track upstream source and `dev/main` to integrate personal changes. Start each feature on `feat/<name>`, using lowercase English letters, digits, and hyphens. [Parallel development with worktrees](#separate-worktrees)

## 1. Confirm the remotes and start development

Run `git status --short --branch`, `git remote -v`, and `git branch -vv` first. The official repository is `SlashVibeTeam/SlashVibe_Screen`. Check the URL before reusing a configured remote.

| Where you cloned from | Upstream source | Where to push contributions |
| --- | --- | --- |
| Official repository | `origin/main` | Add your fork as `fork` before submitting a PR and push there |
| Personal fork | Add the official repository as `upstream` and track `upstream/main` | The fork is already `origin`; push there |

For a direct clone of the official repository, set the tracking branch explicitly.

```sh
git fetch origin
git branch --set-upstream-to=origin/main main
```

For a clone of a personal fork, add the official remote once.

```sh
git remote add upstream https://github.com/SlashVibeTeam/SlashVibe_Screen.git
git fetch upstream
git branch --set-upstream-to=upstream/main main
```

For a fresh clone or a clean, fast-forwardable `main`, run the following commands. The ancestry check guards against local-only commits. For existing local commits, use the synchronization procedure below.

```sh
git switch main && git merge-base --is-ancestor HEAD '@{upstream}' &&
git merge --ff-only '@{upstream}' &&
git switch -c dev/main main
```

Create `dev/main` once. Later, run `git switch dev/main` and confirm it with `git branch --show-current`. Stage changes by scope and review `git diff --cached` before committing. If you have uncommitted changes on your own `main` and no `dev/main` yet, `git switch -c dev/main` carries those changes into the new branch.

## 2. Integrate upstream updates

Save your work on `dev/main` and confirm a clean tree with `git status --short`. The following steps apply to both remote setups. The comparison prints upstream-only commits on the left and local-only commits on the right.

```sh
git switch main
git fetch
git rev-list --left-right --count '@{upstream}...HEAD'
```

- If the right count is zero, fast-forward and merge using the commands below.
- If the right count is positive, identify the local-only commits and their owners with `git log --left-right --oneline '@{upstream}...HEAD'`. For your own commits, record `git rev-parse HEAD` on clean local `main` and rename it with `git branch -m backup/main-before-sync`, using an unused backup name. Confirm the backup points to the recorded SHA. Recreate the official baseline with `git switch -c main --track origin/main`, substituting `upstream/main` for fork clones. Merge or cherry-pick the needed backup commits into `dev/main`. Preserve commits owned by other contributors until the maintainer confirms where they belong.

```sh
git merge --ff-only '@{upstream}' &&
git switch dev/main &&
git merge main
```

Resolve conflicts using `git status`, stage the resolutions with `git add -- path/to/file`, and run `git merge --continue`. Use `git merge --abort` to return to the pre-merge state. Review the resulting diff and run relevant tests.

## 3. Develop a feature and integrate it locally

With a clean worktree, create a feature branch from the selected `dev/main` commit.

```sh
git switch -c feat/led-status dev/main
```

Commit related code, tests, and documentation together and record the candidate SHA. If upstream changes during development, synchronize `main` and `dev/main` first. If another task landed on `dev/main`, merge that branch into your feature before accepting it. For a separate worktree, run the merge in the task directory.

```sh
git switch feat/led-status
git merge dev/main
git log --oneline dev/main..HEAD
git diff --stat dev/main...HEAD
git diff --check dev/main...HEAD
```

Resolve conflicts and verify functionality. In the worktree for your development branch, accept the tested feature using a fast-forward.

```sh
git switch dev/main
git merge --ff-only feat/led-status
```

If the fast-forward is rejected, merge the latest `dev/main` into the feature, test, and retry. After confirming integration with `git branch --merged dev/main`, clean up with `git branch -d feat/led-status`. Keep a PR source branch until review is complete. For branches checked out in a separate worktree, remove the worktree first.

### Separate worktrees

Parallel tasks can start in separate directories from the same `dev/main` baseline.

```sh
git worktree add -b feat/led-status ../screen-led dev/main
git worktree add -b feat/mic-battery ../screen-mic dev/main
git worktree list
```

Develop in each task directory and merge `dev/main` there when needed. Git permits a branch to be checked out in one worktree at a time. After the task commits are integrated and its worktree is clean, run `git worktree remove ../screen-led` from another worktree, then clean up the branch. Record the owner, starting commit, target branch, and exit condition for isolated delivery or combined verification worktrees.

## 4. Open an upstream PR from your fork

Each PR delivers an independently verifiable feature or a reproducible bug fix. State the acceptance goal in one sentence and check **Files changed** against it. For example, an onboard LED status command can include GPIO readback and command output. An unrelated OTA disconnect fix has its own entry point and acceptance criteria.

Synchronize with upstream first. If you cloned the official repository, create a personal fork on GitHub and add it with `git remote add fork https://github.com/YOUR_ACCOUNT/SlashVibe_Screen.git`, replacing `YOUR_ACCOUNT`. If you cloned your own fork, use `origin` in place of `fork` in the push commands.

To use the feature branch directly, review the complete diff against the official baseline and push if it contains the intended feature and dependencies. Keep the source branch through review.

```sh
git switch feat/led-status
git log --oneline main..HEAD
git diff main...HEAD
git push -u fork feat/led-status
```

If all changes on `dev/main` belong in the PR, push it with `git push -u fork dev/main` and use it as the source. To contribute only one integrated task, create a PR branch from the latest official baseline. Replace `COMMIT_SHA` with the actual SHA and cherry-pick the relevant commits and dependencies from oldest to newest, then verify the PR branch.

```sh
git switch -c pr/main/led-status main
git log --reverse --oneline main..dev/main
git cherry-pick COMMIT_SHA
git diff main...HEAD
git diff --check main...HEAD
git push -u fork pr/main/led-status
```

In GitHub's **New pull request**, select **compare across forks**. Set the base repository to `SlashVibeTeam/SlashVibe_Screen` and the base branch to `main`. Set the source repository to your fork and the compare branch to the branch you pushed. Use the [PR template](../../.github/pull_request_template.md). Subsequent pushes to the same source branch update the PR.

### Write a reviewable PR description

- **Entry point and expected behavior.** State the relevant page, command, or API, the trigger, and the visible result. For a fix, describe the previous behavior.
- **Test cases.** Give the environment, preconditions, inputs or steps, and observable success criteria. Cover the main path and any affected boundaries, failures, or regressions. Link automated cases and commands or provide reproducible manual steps.
- **Observed results.** Record outputs, assertions, or log locations for each test. For skipped tests, record the reason and remaining checks. Identify host or Simulator results separately. Maintainers arrange hardware acceptance.

Example entry point and expected behavior for the LED status query: `SVDBG:LED STATUS [request]` returns the request number and current LED state. On V6, use the existing CDC connection and check the returned ID and state.

| Scenario | Preconditions and steps | Expected result | Example result |
| --- | --- | --- | --- |
| Normal query | Initialize the host GPIO stub with the LED off and call the handler with `STATUS 12` | Reply includes `op=STATUS`, `request=12`, `result=ESP_OK`, and `enabled=0` | Host `startup` case passes the field assertions |
| Invalid ID | Record the GPIO write count and pass `STATUS 0` | Returns `ESP_ERR_INVALID_ARG` and leaves the GPIO write count unchanged | Host `invalid` case passes return value and write count assertions |

These examples record host command handler results. Use the actual revision and environment in your PR.

## 5. Integrate, revert, and release

After PR merge, synchronize the two local branches as in section 2. Squash or cherry-pick merges change commit SHAs, so verify the PR merge record and actual file diff. If a temporary PR branch was merged without rewriting, confirm it is in the latest `main` before deleting it with `git branch -d pr/main/led-status`. Keep personal changes on `dev/main` and push to your own fork for a backup.

Maintainers verify the official PR target and final diff, then select software and V6 hardware checks based on scope. Hardware checks such as display timing need measurements from the same V6 candidate. Maintainers mark missing hardware or connections as `BLOCKED_V6`. To revert a shared change, branch from the synchronized baseline, run `git revert <commit>`, verify, and open a PR. For a merge commit, inspect the parents and mainline before choosing `git revert -m 1 <merge>`.

Synchronize source against the official `main`. Before installing official firmware, match the release tag, `version.txt`, V6 profile, build commit, and image SHA-256. An example repository tag is `screen-v0.3.146-v6`. Use the [evidence rules](../../AGENTS.md) and [Screen OTA verification](ota.md) to record device and OTA results.
