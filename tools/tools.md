# Tools

| Tool | Kind | What it does | Date |
|---|---|---|---|
| `tools/wtscan.cpp` (`build/wtscan.exe`) | reusable | `wtscan [--threads 4] FOLDER...`: loads every .wav below the folders as an FDAM wavetable (the plugin's own loader), reports failures with reasons, frame counts, non-finite samples and load times. Run it below-normal priority. Measured 2026-12-19 on both Serum table folders: 9096/9096 load, 0 non-finite, median 100 ms per table (4 threads) | 2026-12-19 |
