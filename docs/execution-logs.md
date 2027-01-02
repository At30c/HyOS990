# Execution, logs and resuming

Update from 16/11/2026.

## Dependencies before the build

The build checks the dependencies before starting its stages. When `deps` is selected, the
installer does this validation before handing over to the following stages. Without `deps`,
the build calls the central pre-check. Kernel and audio also run the pre-check when executed
directly.

The positive result is stored in `$HYOS_OUT_DIR/.cache/dependencies/`, separated by tools
root. The key is the SHA-256 of `scripts/dependencies.sh`. With the same catalog, checks
already completed are reused: there is no new probing of tools or compiler hashes at each
stage. A global receipt covers the groups of the stages; isolated calls of smaller operations
can also store the receipt of their own group. A full installation has a separate record,
written only after its preparation finishes.

If the catalog changes, the check becomes mandatory again. A failure is not stored as success
and invalidates earlier contradictory global receipts. To check again explicitly, including
after removing tools outside the builder:

```bash
bash scripts/dependencies.sh check
```

This command ignores the cache. `HYOS_DEPS_FORCE=1` also forces a check. The cache does not
watch external changes to the tools while the catalog stays the same. Validation of
configurations, firmware integrity and identification of the kernel code/configuration
remain separate operations; they are not replaced by the dependency receipt.

## Extraction once per firmware/version

Besides the existing per-step markers, a completed extraction has:

- `.stamps/extract.done`: level completed and SHA-256 of the output list;
- `.stamps/extract.files`: inventory of the files, links and directories produced.

With the outputs present, a new run reuses the extraction. If an output disappears or the
inventory is damaged, the version is redone from the original package. The generated files
of that version are replaced; the downloaded firmware is preserved. If the original package
is also missing, it has to be downloaded first. The package itself is not needed to reuse a complete
extraction (02/01/2027): with no package downloaded, the extractor reuses the one complete extraction
that matches the donor configuration (device, region, version; the method too for extractions that
recorded their package in `.stamps/source`), and asks for `--version` when several match. Hashes of all extracted content are not
calculated: the automatic check verifies presence and the integrity of the inventory.

Old extractions that were already cleaned up are adopted without redoing the firmware: first
the partitions, metadata, fs_config paths and required stock images are checked. When they
are complete, they receive the new inventory. An interrupted stage can still resume through
the per-step markers. An extraction with `--skip-filesystems` does not replace the full
extraction of the filesystems. `--reextract` in the build or `--force` in the extractor still
allow redoing a version explicitly. The version lock lives outside the disposable folder.

## Log on every run

`scripts/logging.sh` writes the runs to `$HYOS_OUT_DIR/logs/`:

| Folder | Content |
|---|---|
| `build/` | General output of each build.sh call |
| `kernel/` | Output of each kernel.sh call, including compiler, warnings and errors |
| `<script>/` | Runs of the other scripts that load the central catalog |

The names contain the UTC date/time and a unique identifier. Each file records start,
script, stdout, stderr, end and exit code. The path of the main log appears in the terminal;
nested auxiliary logs are written without announcing all paths. Help calls, dry runs and
failures also produce a log. A dry run still does not install, download or extract firmware.

Both channels are preserved: a script that only returns a path on stdout still returns only
that path. The logger waits for both writers before finishing, without turning a compiler
failure into success. The full arguments of the call are not added to the header.

The individual dependency lines and detailed extraction tables go to the logs. The terminal
shows the summary of the stages and the errors needed to act. The native kernel output is
still visible and also saved. Since the channels go through the logger, tools that detect a
TTY may choose their progress format for logs.

Since 02/01/2027 the module scripts of the port (`apply.sh` in `patches`, `compile.sh` in `apps`)
write only to logs: their own, `out/port/<device>-lineage/state/mod/<id>/apply.log` or
`compile.log`, copied into the port log and the build log between `### <script> of <module>:
output` and `### ...: end (exit N)` lines. The terminal keeps the `- [patches N/M]` and
`- [apps]` line of each module; the jar patches printed whole smali methods and apktool lines
there. A failed script prints its exit code and the last 40 lines of its log before the error.
`scripts/logging.sh` exports `HYOS_TOP_LOG`, the log of the outermost run, for that copy.
The module order (about 105 lines) is printed in full only by `scripts/port.sh plan` and
`./build.sh --dry-run`; the `base`, `patches` and `apps` stages write it to the same logs and print
one line, `Application order: N modules, device D (list in the log; ...)`.
The ShitBootloader loader kernel that `scripts/kernel_slot.sh` builds in the `images` stage follows
the same rule (`out/package/<device>-lineage/kernel-slot/loader-kernel.log`, one result line on the
terminal); the `kernel` stage keeps its compiler output on the terminal.

## Checks performed

Tests of logs/cache, build, dependencies, extraction, kernel, downloader and port. They
include SHA change, reuse, failure before the build, preservation of channels/exit code,
repeated extraction without redoing, recovery of a missing output and adoption of an old
extraction. Downloads/kernel builds were simulated; there was no new real firmware
extraction, kernel build or flash.
