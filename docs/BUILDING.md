# Building a release

Nothing is built by uploading or changing files. Only the button does it.

1. Repository page > **Actions** > **Build and release** > **Run workflow** > pick systems >
   **Run workflow**.
2. Wait. A green tick means done; the files are under **Releases**.
3. On a red cross, open the run, open the failed step and copy the last lines of the log.

A build downloads Dolphin's source, adds the relay, runs automated tests and only then uploads.

Private repositories get a limited number of free build minutes per month, and Windows minutes
count more than Linux ones (see GitHub: Settings > Billing).

## A new Dolphin version

1. Edit `DOLPHIN_TAG` (for example `2611`).
2. Edit `DOLPHIN_COMMIT`: on github.com/dolphin-emu/dolphin open **Tags**, click the short code next
   to that tag and copy the full 40-character commit ID.
3. Raise the patch number in `VERSION` (`0.4.1`, `0.4.2`, `0.4.3`, etc. — every build must have a higher version so Windows and Debian installers upgrade cleanly).
4. Run the workflow.

If the build stops at "git apply", Dolphin changed its netplay server and `patches/dolphin.patch`
has to be adjusted.

## What is where

| Path | Content |
|---|---|
| `relay/` | The relay: `RelayCore` (no window), `Main.cpp` (window), `Test.cpp` |
| `patches/dolphin.patch` | Changes to Dolphin's netplay server |
| `prepare.py` | Fetches Dolphin and adds the two items above |
| `tests/` | Automated test with made-up game files |
| `packaging/` | Windows installer and Debian package |
