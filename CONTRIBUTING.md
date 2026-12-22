# Contributing to Nuvio Noir

You can help by testing the remote controls on LG webOS, translating the interface, reporting a bug or sending a patch. The host tests run without a TV or an account.

- [Report a bug](https://github.com/rrishi0309/nuvio-noir/issues/new?template=bug_report.yml) with the app version, [TV model and webOS version](docs/compatibility.md#reporting-your-setup) and the shortest steps that reproduce it.
- [Propose a feature](https://github.com/rrishi0309/nuvio-noir/issues/new?template=feature_request.yml) or talk through a design in [Ideas](https://github.com/rrishi0309/nuvio-noir/discussions/categories/ideas).
- [Ask a setup question](https://github.com/rrishi0309/nuvio-noir/discussions/categories/q-a) in GitHub Discussions or check the [roadmap](docs/ROADMAP.md) to see what's in progress.

Issues and discussions are public. Before posting, remove account details, tokens, QR codes, device identifiers, network addresses, personalized addon URLs and stream links. Check screenshots too. If a log helps, share only a short excerpt you've reviewed. Keep private configuration, device state and raw logs out of Git.

## Start a change

1. [Fork the repository](https://github.com/rrishi0309/nuvio-noir/fork), clone your fork and create a branch from the latest `main`.
2. Keep the change focused. For a bug fix, add a regression test or list the remote buttons that reproduce the bug. For a new setting, explain how to reach it using just the arrows, OK and Back.
3. Run the relevant tests below. Say which checks ran on your computer and which ran on a TV.
4. Push the branch to your fork. On the [comparison page](https://github.com/rrishi0309/nuvio-noir/compare), choose **compare across forks** and select your branch. Set the base to the protected `main` branch of `rrishi0309/nuvio-noir`.
5. Open a pull request. Link any related issue and describe what viewers will notice. The `tests` check runs the host tests and `webos` builds the TV app. A maintainer may need to approve your first CI run.

## Run locally

On Ubuntu, install the same dependencies as CI and run the suite from the repository root.

```sh
sudo apt-get install build-essential libsdl2-dev libgles-dev libcurl4-openssl-dev zlib1g-dev python3
KEYS=/dev/null SB_ASAN=1 bash tests/run-all.sh
```

For a quick check, run a single suite such as `bash tests/interface/run.sh` or `bash tests/nuvio/run.sh`.

The [build guide](docs/building.md) covers macOS, the ARM toolchain and packaging. For a Mac preview without embedded keys, run `KEYS=/dev/null SB_SHOW=1 tools/build.sh mac --run`. Use the arrow keys to move, Enter to select and Escape to go back.

## What helps reviewers

- For **TV navigation**, include the starting screen, buttons pressed, focus after Back and pointer or wheel behavior. For layout changes, include a screenshot with sample data if possible. Check a right-to-left language if alignment changes.
- For **playback**, list the container, video and audio formats, subtitle type and whether the problem occurs after seeking or resuming. Include both the source label and the format the TV reports. See the [Dolby checks](docs/DOLBY.md).
- For **sync**, use profiles with sample data and list the TV and phone actions in order. Check profile switching and retries after a failed request.
- For **performance**, mention any extra work at startup, network requests, memory use or delays as you move between posters.

Match the surrounding C code and avoid unrelated formatting changes. Preserve upstream credits and third-party notices. The project uses [GPL-3.0](LICENSE).
