# Contributing to Nuvio Noir

You can help with a remote-control walkthrough, a translation, a bug report or a code change. The app targets LG webOS. You can run the host tests without a TV or an account.

- [Report a bug](https://github.com/rrishi0309/nuvio-noir/issues/new?template=bug_report.yml) with the app version and the shortest steps that show it.
- [Propose a feature](https://github.com/rrishi0309/nuvio-noir/issues/new?template=feature_request.yml) or discuss a design in [Ideas](https://github.com/rrishi0309/nuvio-noir/discussions/categories/ideas).
- [Ask a setup question](https://github.com/rrishi0309/nuvio-noir/discussions/categories/q-a) or check the [roadmap](docs/ROADMAP.md) for work in progress.

Public reports are visible to everyone. Remove account details, tokens, QR codes, device identifiers, network addresses, personalised addon URLs and stream links. Share a short, reviewed excerpt if a log is useful. Keep private configuration, device state and raw logs out of Git.

## Start a change

1. [Fork the repository](https://github.com/rrishi0309/nuvio-noir/fork), clone your fork, and create a branch from the latest `main`.
2. Keep each change focused. For a bug, add a small regression test or describe a repeatable remote sequence. For a new setting, explain how a viewer can find it with just arrows, OK and Back.
3. Run the relevant tests below. Mention which checks ran on a host and which ran on an actual TV.
4. Push your branch to your fork. On the [comparison page](https://github.com/rrishi0309/nuvio-noir/compare), choose **compare across forks** and select your branch. Keep `rrishi0309/nuvio-noir` and `main` as the base.
5. Open a pull request. Link any relevant issue and explain the visible change. The `tests` and `webos` checks run the host tests and build the TV app. A maintainer may need to approve the first CI run from a new contributor.

## Run locally

On Ubuntu, install the same dependencies as CI and run the suite from the repository root.

```sh
sudo apt-get install build-essential libsdl2-dev libgles-dev libcurl4-openssl-dev zlib1g-dev python3
KEYS=/dev/null SB_ASAN=1 bash tests/run-all.sh
```

For a quick check, run one suite such as `bash tests/interface/run.sh` or `bash tests/nuvio/run.sh`. The [build guide](docs/building.md) covers macOS, the ARM toolchain and packaging. Use `KEYS=/dev/null SB_SHOW=1 tools/build.sh mac --run` for a preview without embedded keys. Arrows move, Enter selects and Escape goes back.

## What helps reviewers

- **TV interface** — Include the starting screen, remote keys, focus after Back and pointer or wheel behavior. For layout changes, include a screenshot with synthetic data when possible. Check a right-to-left language if alignment changes.
- **Playback** — Include the container, video and audio formats, subtitle type and whether the issue occurs after seeking or resuming. Distinguish a source label from the format the TV reports. See the [Dolby checks](docs/DOLBY.md).
- **Sync** — Use synthetic profiles and include the order of TV and phone actions. Check switching profiles and retrying after a failed request.
- **Performance** — Note any added startup work, requests, memory use or delays when moving between posters.

Match nearby C code and keep formatting changes focused. Keep upstream attribution and third-party notices intact. The project uses [GPL-3.0](LICENSE).
