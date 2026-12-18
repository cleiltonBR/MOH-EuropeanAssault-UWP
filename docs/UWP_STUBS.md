# Unresolved stubs — classification and resolution plan

This document classifies the unresolved call-target stubs reported by the
private recompilation run and states what each class requires. It invents
no counts: the only numbers below are the ones already documented in
[UWP_PORTING_STATUS.md](UWP_PORTING_STATUS.md) and
[DEFAULT_XBE_ANALYSIS.md](DEFAULT_XBE_ANALYSIS.md). The exact per-stub list
contains generated, game-derived material, so it is produced and kept in
the private pipeline (see "How the exact list is generated"); only
aggregate counts may be copied back into this public document.

## Documented baseline

From the successful private pipeline run (UWP_PORTING_STATUS.md):

- 21,149 total functions; 21,142 translated; 0 translation failures.
- **255 unresolved call-target stubs** and 7 manual functions (the manual
  functions are separate from the 255).
- 85 generated C chunks plus dispatch, declarations, types and
  unresolved-stub files.
- The largest known concentration of stubs is in the embedded Xbox library
  sections **D3D, DSOUND, XPP and XGRPH**; they are Xbox SDK/runtime
  compatibility work, not candidates for blind empty functions.
- Per-section and per-class counts are **not yet published** in this
  repository. The audit tools below generate them; until that output is
  reviewed, any per-section number would be a guess.

A stub here is a `sub_XXXXXXXX` body in the generated
`recomp_stubs_unresolved.c` whose only behaviour is
`RECOMP_STUB_HIT(0xXXXXXXXXu)` instrumentation. A stub being reached at
runtime means the game called code the recompiler did not translate; what
that code was supposed to do (return value, stack cleanup, side effects)
is exactly what classification must establish before replacing it.

## Classification axes

The two audit tools classify every stub on independent axes. A stub's
resolution route is decided by the combination, not by any single axis.

### 1. XBE section (where the target address lies)

Section map from DEFAULT_XBE_ANALYSIS.md (12 sections; stub counts to be
filled in from the audit, not estimated):

| Section | Virtual address | Virtual size | Stub count |
|---|---:|---:|---|
| .text | `0x00011000` | 2,912,876 | audit |
| D3D | `0x002D8280` | 80,568 | audit (known concentration) |
| DSOUND | `0x002EBD40` | 37,884 | audit (known concentration) |
| XGRPH | `0x002F5140` | 5,577 | audit (known concentration) |
| XPP | `0x002F6720` | 32,392 | audit (known concentration) |
| .rdata | `0x002FE5C0` | 356,080 | audit |
| .data | `0x003554C0` | 1,970,364 | audit |
| DOLBY | `0x00536580` | 29,056 | audit |
| $$XTINFO / $$XTIMAGE / $$XSIMAGE / .XTLID | `0x0053D700`… | small | audit |
| OUTSIDE_SECTIONS | — | — | audit |

`OUTSIDE_SECTIONS` is the audit's label for a target that falls in no
mapped section.

### 2. Overlap with detected functions

`tools/audit_recomp_output.py` labels each stub:

- `exact_detected_function` — a detected function starts exactly at the
  stub address, yet the translator still emitted a stub.
- `inside_detected_function` — the address lies inside a detected
  function (the audit records which one as `containing_function`).
- `not_covered_by_detected_function` — no detected function covers it.

### 3. Incoming-xref triage

`tools/audit_unresolved_stub_context.py` additionally labels each stub
(descriptive triage, not a final classification):

- `outside_xbe_sections`, `inside_detected_function`,
  `direct_call_target` (a static `call` xref reaches it),
  `control_flow_target` (a jump-type xref reaches it),
  `no_static_incoming_xref`, or `other_xref_target`.

It also records the generator's stub note, the direct callers
(`call`/`kernel_call` xrefs), and a disassembly of the bytes at the target
so a human can see what the original code does.

## What each class requires

### By section

- **D3D / DSOUND / XGRPH / XPP (embedded Xbox library code).** This is
  statically linked SDK library code, and the documented concentration of
  stubs. The right unit of work is the library boundary, i.e. runtime
  HLE: identify the API entry point from its callers and context
  disassembly, then implement its observable contract (arguments, return
  value, stack cleanup, state side effects) against the UWP host —
  graphics/presentation for D3D, audio output for DSOUND, and whatever
  host service the XGRPH/XPP entry points turn out to front, which must
  be identified from callers before assuming. Translating library
  internals instruction-by-instruction is the fallback for entry points
  whose contract cannot be isolated, not the default. The desktop port
  already sets the precedent: `source/mygame/src/recomp_manual.c` carries
  hand-written `_enter` hooks at library addresses (for example
  `sub_002DE0C0_enter` in the D3D range and `sub_002ECCBF_enter`,
  `sub_002F15BD_enter`, `sub_002F3C24_enter` in the DSOUND range). Those
  hooks prove the interception pattern works; they do not prove any
  particular stub is already covered.
- **DOLBY.** Audio-related library section by name; treat like DSOUND
  until the audit shows whether any stub actually lands here.
- **.text (game code).** A stub here is a function-discovery or
  translation gap in the game itself, not an SDK boundary. It requires
  better discovery (seed the function, fix the detector/translator, or
  write a manual function) — HLE is the wrong tool, and an empty stub
  silently changes game behaviour.
- **.rdata / .data / $$XT\* / .XTLID (non-code sections).** A call target
  in data is a red flag: computed/indirect target resolved wrongly,
  jump-table entry misread, or data interpreted as code. Investigate the
  caller and the target computation first; do not implement a function
  there.
- **OUTSIDE_SECTIONS.** Same investigation as data-section targets, plus
  checking for kernel-thunk or otherwise synthetic addresses that the
  runtime is expected to intercept rather than translate.

### By overlap / triage

- `exact_detected_function`: discovery succeeded, translation declined.
  Find out why (ABI recovery, manual-function overlap, translator limit)
  and either fix the translator input or supply a manual implementation
  with the recovered signature. Never leave the stub as a silent no-op.
- `inside_detected_function`: a mid-function entry — alternate entry
  point, jump-table target, or tail-call landing pad. The fix is
  structural: split the containing function or register the extra entry
  so the target is translated as part of real code. Stubbing it breaks
  the containing function's control flow.
- `not_covered_by_detected_function` + `direct_call_target`: discovery
  missed a real function. In .text, seed it and recompile; in a library
  section, this is the normal HLE candidate shape.
- `control_flow_target`: reached by a jump, not a call — likely a shared
  tail, thunk, or jump-table case. Resolve with the containing/originating
  function, not as an independent API.
- `no_static_incoming_xref`: possibly reached only indirectly (vtable,
  function pointer, callback registration) or genuinely dead. Deadness
  must be proven, not assumed: keep the `RECOMP_STUB_HIT` instrumentation
  and check runtime logs across menu and gameplay before deprioritising.
  A stub that never fires in tested paths is "not yet observed", not
  "safe".
- The **7 manual functions** are not stubs; they are already hand-written.
  They need review for UWP-host compatibility, not classification here.

### Cross-cutting rules

- No silent no-op replacements where behaviour is affected
  (UWP_PORTING_STATUS.md guardrail). Every replacement states its
  contract: arguments, return, stack cleanup, side effects, and how it
  was verified.
- Prefer one HLE implementation per library entry point over per-caller
  patches; callers recorded by the audit are evidence for the contract,
  not separate work items.
- Runtime evidence closes a stub: `RECOMP_STUB_HIT` no longer firing for
  that address in the paths that used to reach it, plus the observable
  behaviour (frame presented, sound played, input read) actually working.
  A green compile closes nothing.

## How the exact list is generated

The XBE and generated code stay in the private repository
(`cleiltonBR/MOH-EuropeanAssault-Private`, workflow
`.github/workflows/private-xbe-recompile.yml`; see
[PRIVATE_XBE_PIPELINE.md](PRIVATE_XBE_PIPELINE.md)). Inside that pipeline,
after recompilation:

1. `tools/audit_recomp_output.py` — static inventory and classification.

   ```text
   python3 tools/audit_recomp_output.py \
     --analysis-dir <analysis> --gen-dir <gen> --report-dir <report>
   ```

   Inputs: `<analysis>/moh_analysis.json` (section map),
   `<analysis>/disasm/functions.json`, `<analysis>/disasm/xrefs.json`,
   `<gen>/recomp_stubs_unresolved.c`, and `<report>/summary.json` from the
   recompilation step. It parses every stub body carrying
   `RECOMP_STUB_HIT`, and for each records address, symbol, section,
   overlap classification, containing function, generator stub note and
   direct callers. Outputs: `<report>/unresolved_stub_audit.json` (full
   records plus counts by section, classification and stub note) and
   `<report>/unresolved_stub_audit.md` (count tables). It refuses to emit
   a report if the parsed stub count differs from `unresolved_stubs` in
   `summary.json`, so a partial parse cannot masquerade as the full list.

2. `tools/audit_unresolved_stub_context.py` — machine-code context
   (requires Capstone and the private XBE).

   ```text
   python3 tools/audit_unresolved_stub_context.py \
     --xbe <default.xbe> --analysis-dir <analysis> \
     --gen-dir <gen> --report-dir <report>
   ```

   For each stub it records section, file offset, containing function,
   all incoming xrefs, the first bytes at the target and their
   disassembly, and the triage class above. Outputs:
   `<report>/unresolved_stub_context.json` and
   `<report>/unresolved_stub_context.md`. It fails loudly unless it finds
   exactly 255 targets, matching the documented run; if a future run
   legitimately changes the count, that check must be updated together
   with UWP_PORTING_STATUS.md, not bypassed.

Both reports are part of the private artifact (retained one day per
PRIVATE_XBE_PIPELINE.md). To update this document, copy only the aggregate
tables (counts by section / classification / triage) from
`unresolved_stub_audit.md` and `unresolved_stub_context.md`; the per-stub
records stay private with the generated code they describe.

## Resolution order

1. Run both audits in the private pipeline; publish the aggregate counts
   here so the 255 stop being a single undifferentiated number.
2. Library-section `direct_call_target` stubs first (D3D, then DSOUND,
   then XPP/XGRPH as identified): HLE at the entry-point boundary, in
   caller-frequency order, since these gate first frame, audio and input.
3. `.text` discovery gaps: seed/recompile or manual functions.
4. `inside_detected_function` / `control_flow_target`: structural fixes in
   discovery, then recompile and re-audit — the stub count should drop
   without any hand-written replacement.
5. Data-section and `OUTSIDE_SECTIONS` targets: caller/target-computation
   investigation; expect recompiler or runtime-interception fixes.
6. `no_static_incoming_xref`: instrument, observe at runtime, and only
   then decide. Re-audit after every batch; a stub leaves this list only
   when a later audit no longer reports it or runtime evidence shows its
   replacement working.
