<p align="right">
  <a href="commit-and-pr.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Commit and Pull Request Conventions

## Commits

- Use an English imperative subject and Conventional Commit form: `type(scope): description`.
- Use `feat`, `fix`, `docs`, `refactor`, `perf`, `test`, `chore`, `build`, or `ci`. Keep the subject at most 72 characters and omit the final period.
- Keep each commit independently reviewable. Describe the final diff, not the debugging journey.
- Review the complete diff, run applicable checks, and exclude credentials, generated firmware, and unrelated files.
- Do not edit the paired changelog files in an ordinary feature, application, or documentation commit. Describe user-visible behavior, compatibility, and release-flow impact in the pull-request body; only a release-preparation change maintained before tagging aggregates those merged changes into both files.
- Creating a commit does not authorize pushing, opening a PR, releasing, or merging.
- Write durable product constraints, data formats, architecture decisions, and acceptance criteria back to their authoritative document. Do not preserve transient debugging notes.

## Pull requests

- Use English for the PR title, following the Conventional Commit format and English imperative style.
- Write the PR body in English and complete `.github/PULL_REQUEST_TEMPLATE.md`.
- Report Build, Host tests, and Device tests separately. Put unperformed hardware work under `Unverified`.
- Pin, rotation, codec-clock, ADC, DMA, Flash-layout, and power changes require the board revision and observed hardware results before the PR is ready to merge.
- Attach a photo or screenshot for display changes and explicitly describe wiring, pin-map, persistent-format, and compatibility impacts.
- In a PR opened to the upstream `FoloToy/ai-passport` project, do not add or modify the repository-root `README.md` or its language versions — the root README is fork-owner reserved content (upstream keeps its overview at `docs/README.md`).

## Branch rules on `master`

`master` carries a repository ruleset (`master: pull requests only, one approval, CI green, never rewritten`). It is enforced by GitHub, not by convention:

- Every change reaches `master` through a pull request. A direct push is refused with `GH013`.
- A pull request needs one approving review from a member with write access. The author cannot approve their own pull request, and `--admin` does not bypass the rule.
- Both `Repository and host checks` and `ESP-IDF 5.5.3 firmware` must pass before the merge. `strict_required_status_checks_policy` is off, so a pull request does not have to be rebased onto the latest `master`.
- `ESP-IDF 5.5.3 firmware` runs on every pull request, including one that only changes documentation. The workflow applies no path filter to its `pull_request` trigger, so the check always reports. A check that never runs could never satisfy a required check, and the pull request would stay blocked forever.
- Force-pushes and branch deletion on `master` are refused.
- No actor bypasses the ruleset, including repository administrators. There is no bypass list to fall back on.

Because the author cannot approve their own pull request, a change needs a second member with write access to review it. If no reviewer is available, wait for one; do not merge without the review.
