# OGSR discovery profiles

`discover_engine.py` is an offline first step toward discovering engine hooks
without PDB files. It reads PE32+ AMD64 executables and never launches or patches
them. It does not install hooks or implement scene streaming.

Source rules refer to OGSR's SoC release named `3.613_SoC`, tag `3.612_SoC`,
commit `68fbac8a952c27623831785abfca7e3dcbc13730`. This is a source reference,
not a claim that an older binary has matching classes or ABI. CoP and Anomaly
have not been validated.

From the repository root in PowerShell:

```powershell
python -m pip install -r SDKRuntime/InGame/tools/requirements.txt
python SDKRuntime/InGame/tools/discover_engine.py scan 'E:\OGSR 3.444\bin_x64\xrEngine.exe' --output output/engine-comparison/3.444.discovery.json
python SDKRuntime/InGame/tools/discover_engine.py scan 'E:\OGSR 3.515\bin_x64\xrEngine.exe' --output output/engine-comparison/3.515.discovery.json
python SDKRuntime/InGame/tools/discover_engine.py verify 'E:\OGSR 3.515\bin_x64\xrEngine.exe' output/engine-comparison/3.515.discovery.json
python -m unittest discover -s SDKRuntime/InGame/tests -p test_engine_discovery.py -v
```

The integration tests use these two local paths and skip unavailable or changed
fixtures. They do not read PDB files. Dependencies are needed only for this
analysis tool, not the existing hook DLL.

## Discovery and evidence

The tool searches for combinations of diagnostic strings, follows RIP-relative
LEA references, checks instruction boundaries by decoding from PE exception
entries, and follows chained unwind records back to their primary entry.
It groups code fragments before matching a role, so an unwind fragment is not
mistaken for a function entry.

Loader call sites supply literal path/filename arguments in RDX/R8. Direct calls
for `$level$/level` and `$level$/level.cform` identify candidate `r_open` entries;
geometry calls identify candidate `rs_open` entries. This is deliberately a
limited analysis. Indirect calls and inlined readers can be missed.

Each candidate includes its RVA, code fragment ranges and hash, supporting
references, and a masked entry fingerprint with the number of matches across
executable sections. RIP-relative displacements and branch immediates are
masked. These fingerprints support revalidation; they are not universal
signatures or proof of function identity across builds.

`verify` requires the exact executable SHA256 and reproduces the discovery
evidence. It rejects changed profiles as well as profiles for another image.
All profiles retain `hook_installation_allowed: false`, `abi_verified: false`
and `runtime_validated: false`.

## Results on the supplied binaries

| Role | 3.444 RVA | 3.515 RVA |
|---|---|---|
| Level loader | `0x23AC0` | `0x22340` |
| Renderer loader | `0x212C50` | `0x207B10` |
| Spawn parser taking reader and optional GUID | `0x69D5A0` | `0x646040` |
| Filesystem regular reader | `0xB37D0` | `0xA9E10` |
| Filesystem streaming reader | `0xB2F40` | `0xA9B20` |

These are static candidates. In 3.444, collision loading is contained in the
level loader and the named/save-game spawn overloads are contained in larger
callers. Their profiles record the ambiguity; those callers must not be used
as standalone spawn overloads. In 3.515, the respective standalone candidates
are `0x47E00`, `0x645CA0` and `0x645740`.

## Before runtime adapters

- Verify parameters, object layouts, virtual slots and allocator ownership in
  each supported binary. Do not construct an `IReader` using SDK class layouts
  simply because its name matches.
- Coordinate opening with existence checks, file enumeration and both reader
  cleanup paths. The game must retain its normal archive/mod resolution for
  resources that do not belong to the edited scene.
- Preserve reader storage until asynchronous consumers finish. The reference
  collision loader builds its model on a worker thread.
- Implement live-state updates and synchronization separately. Intercepting
  initial loading does not itself implement continuous scene streaming.
