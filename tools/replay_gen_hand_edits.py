#!/usr/bin/env python3
"""Replay the hand edits recorded in source/gen_hand_edits.txt onto a fresh gen/.

Why this tool is deliberately conservative
-------------------------------------------
source/gen_hand_edits.txt records, for each edit, the file, the line number
the edited code occupies in *this port's own* generated tree, the enclosing
``sub_XXXXXXXX`` function (or ``None`` for file scope), and the code line(s)
carrying a ``/* MARKER */`` comment.  It does not record the original
function's start line or any surrounding context lines.  Two consequences:

* The marker alone cannot prove an edit is already present: markers repeat
  (``AI-TUNING`` appears 18 times, ``CORPSE-EXPERIMENT`` 14).  Idempotence
  is therefore decided by the *exact code line(s)* being present inside the
  *target function's body* (whole file for ``None`` edits), counting
  multiplicity.  The same exact line in a different function does not count.
* A relative-to-function-start offset cannot be derived from the edits file
  alone.  If the recorded absolute line does not fall inside the target
  function in the fresh tree (the function moved), this tool refuses to
  guess.  Supply ``--reference-gen`` pointing at the original edited tree
  and the offset ``edit_line - function_start_line`` measured there is
  applied to the function start in the fresh tree instead.

Insertion point: the code is inserted *before* the recorded line, so it
lands on the recorded line number.  (In the edited tree the hand-written
code sits on that line; in a fresh tree that line holds the following
original code.  Inserting after it would place every edit one line late.)

Not every recorded edit is an insertion.  Some are modifications of an
existing generated line (a changed constant, a changed condition, a lone
closing brace, an unbalanced fragment whose other half is original code).
Inserting those would duplicate a push, duplicate a branch, or unbalance
braces, so they are classified MANUAL-REVIEW and block the run until a
human applies them by hand (after which the exact-line check sees them as
present) or explicitly passes ``--force-manual`` after reviewing each one.

Atomicity: if any edit is unappliable or pending manual review, nothing is
written at all and every not-applied edit is listed.  A partially replayed
gen/ that looks complete is worse than an untouched one.

Exit codes: 0 = every edit applied or already present (with ``--check``:
every edit already present); 1 = some edit not applied / not present;
2 = the edits file itself could not be parsed.

Usage:
    python3 tools/replay_gen_hand_edits.py GEN_DIR [--check]
            [--edits source/gen_hand_edits.txt]
            [--reference-gen ORIGINAL_EDITED_GEN_DIR]
            [--force-manual]

Always review the resulting diff before building: with no reference tree,
"the recorded line lies inside the named function" is the strongest check
the recorded data supports.
"""
from __future__ import annotations

import argparse
import re
import sys
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path

HEADER_RE = re.compile(
    r"^(recomp_\d+\.c):(\d+)\s+in\s+(sub_[0-9A-Fa-f]{8}|None)\s*$"
)
MARKER_RE = re.compile(r"/\*\s*(.*?)\s*\*/")

STATUS_PRESENT = "already-present"
STATUS_APPLY = "apply"
STATUS_MANUAL = "manual-review"
STATUS_FAIL = "unappliable"


@dataclass
class Edit:
    index: int  # order in the edits file, 0-based
    filename: str
    line: int  # recorded line number in the edited tree, 1-based
    function: str | None  # "sub_XXXXXXXX" or None for file scope
    code_lines: list[str]  # verbatim, as recorded (indentation included)

    @property
    def marker(self) -> str:
        match = MARKER_RE.search("\n".join(self.code_lines))
        return match.group(1) if match else "(no marker)"

    @property
    def stripped(self) -> tuple[str, ...]:
        return tuple(line.strip() for line in self.code_lines)

    def label(self) -> str:
        where = self.function if self.function else "None"
        return f"{self.filename}:{self.line} in {where} /* {self.marker} */"


@dataclass
class Planned:
    edit: Edit
    status: str
    detail: str
    insert_before: int | None = None  # 0-based index into the original file
    actual_file: str | None = None  # resolved file (layout may differ)


class ParseError(Exception):
    pass


def parse_edits(path: Path) -> list[Edit]:
    """Parse gen_hand_edits.txt strictly; collect every problem, then fail."""
    problems: list[str] = []
    edits: list[Edit] = []
    current: Edit | None = None
    seen_header = False

    for lineno, raw in enumerate(
        path.read_text(encoding="utf-8").splitlines(), start=1
    ):
        header = HEADER_RE.match(raw)
        if header:
            seen_header = True
            filename, line, function = header.groups()
            current = Edit(
                index=len(edits),
                filename=filename,
                line=int(line),
                function=None if function == "None" else function,
                code_lines=[],
            )
            edits.append(current)
            continue
        if not raw.strip():
            continue
        if raw[:1] in (" ", "\t"):
            if current is None:
                problems.append(f"line {lineno}: code line before any header")
            else:
                current.code_lines.append(raw.rstrip())
            continue
        if not seen_header:
            continue  # preamble prose before the first edit
        problems.append(f"line {lineno}: unrecognised line: {raw!r}")

    for edit in edits:
        if not edit.code_lines:
            problems.append(f"{edit.label()}: header with no code lines")
        if edit.line < 1:
            problems.append(f"{edit.label()}: line number must be >= 1")
    if not edits:
        problems.append("no edits found")
    if problems:
        raise ParseError("\n".join(problems))
    return edits


def strip_comments_and_strings(line: str, in_block_comment: bool) -> tuple[str, bool]:
    """Blank out comments/strings/chars so braces can be counted safely."""
    out: list[str] = []
    i = 0
    while i < len(line):
        pair = line[i : i + 2]
        if in_block_comment:
            if pair == "*/":
                in_block_comment = False
                i += 2
            else:
                i += 1
            continue
        if pair == "/*":
            in_block_comment = True
            i += 2
            continue
        if pair == "//":
            break
        char = line[i]
        if char in ("\"", "'"):
            i += 1
            while i < len(line):
                if line[i] == "\\":
                    i += 2
                    continue
                if line[i] == char:
                    i += 1
                    break
                i += 1
            out.append(" ")
            continue
        out.append(char)
        i += 1
    return "".join(out), in_block_comment


def find_function(lines: list[str], name: str) -> tuple[int, int] | None:
    """Return (definition index, closing-brace index), both 0-based.

    Returns None if there is no definition.  Raises ValueError if there are
    several definitions or the body never closes.
    """
    def_re = re.compile(
        r"^\s*void\s+" + re.escape(name) + r"\s*\(\s*void\s*\)\s*(\{)?\s*$"
    )
    starts = [i for i, line in enumerate(lines) if def_re.match(line)]
    if not starts:
        return None
    if len(starts) > 1:
        raise ValueError(
            f"{name} is defined {len(starts)} times "
            f"(lines {[s + 1 for s in starts]}); refusing to pick one"
        )
    start = starts[0]
    depth = 0
    opened = False
    in_block = False
    for i in range(start, len(lines)):
        code, in_block = strip_comments_and_strings(lines[i], in_block)
        depth += code.count("{") - code.count("}")
        if "{" in code:
            opened = True
        if opened and depth == 0:
            return start, i
        if not opened and i > start + 1:
            break  # declaration-like or malformed; no body follows
    raise ValueError(f"{name} at line {start + 1}: body never closes")


def manual_reasons(edit: Edit) -> list[str]:
    """Heuristics for edits that modify existing code instead of inserting.

    Inserting any of these verbatim would corrupt the generated code, so a
    human must apply them (or explicitly force them after review).
    """
    reasons: list[str] = []
    code = "\n".join(edit.code_lines)
    stripped = code.strip()
    bare, _ = strip_comments_and_strings(code, False)
    if stripped.startswith("}"):
        reasons.append("closing-brace edit; inserting it unbalances the function")
    if re.search(r"\bwas\s+(0x[0-9A-Fa-f]+|\d+)", code):
        reasons.append("comment records a changed value ('was ...'); "
                       "this replaces an existing line, it is not an insertion")
    if bare.count("{") != bare.count("}"):
        reasons.append("unbalanced braces; the other half is original code "
                       "that this file does not record")
    if re.match(r"PUSH32\s*\(", stripped):
        reasons.append("modified PUSH32 argument; inserting it duplicates the push")
    if re.match(r"if\s*\(.*\b(CMP_|_fa\b|_fb\b|_fas\b|_fbs\b|_fca\b|_fcb\b)",
                stripped):
        reasons.append("modified generated condition; inserting it duplicates the branch")
    if re.match(r"_(fa|fb|fas|fbs|fca|fcb)\s*=", stripped):
        reasons.append("modified generated comparison setup")
    return reasons


def count_block(scope_lines: list[str], stripped: tuple[str, ...]) -> int:
    """How many times the exact code block occurs (contiguous) in scope."""
    scope = [line.strip() for line in scope_lines]
    width = len(stripped)
    return sum(
        1 for i in range(len(scope) - width + 1)
        if tuple(scope[i : i + width]) == stripped
    )


class Tree:
    """A gen/ directory with lazily loaded files.

    Layout-agnostic: the private gen may be split as recomp_NNNN.c, a
    single recompiled.c, or nested in subfolders.  Files are resolved by
    name anywhere under root, and functions are located by scanning every
    .c file, so recorded filenames are a hint, not a requirement.
    """

    def __init__(self, root: Path):
        self.root = root
        self._cache: dict[str, list[str] | None] = {}
        self._paths: dict[str, Path] = {}
        if root.is_dir():
            for path in sorted(root.rglob("*")):
                if path.is_file() and path.suffix in (".c", ".h"):
                    rel = str(path.relative_to(root))
                    self._paths.setdefault(path.name, path)
                    self._paths[rel] = path
        self._func_index: dict[str, str] | None = None

    def listing(self) -> list[str]:
        return sorted(self._paths)

    def lines(self, filename: str) -> list[str] | None:
        if filename not in self._cache:
            path = self._paths.get(filename) or (self.root / filename)
            self._cache[filename] = (
                path.read_text(encoding="utf-8", errors="replace").splitlines()
                if path.is_file()
                else None
            )
        return self._cache[filename]

    def path_of(self, filename: str) -> Path:
        return self._paths.get(filename) or (self.root / filename)

    def file_defining(self, function: str) -> str | None:
        """Relative path of the .c file defining `function`, if any."""
        if self._func_index is None:
            self._func_index = {}
            def_re = re.compile(r"^\s*void\s+(sub_[0-9A-Fa-f]{8})\s*\(\s*void\s*\)")
            for rel in sorted(set(self._paths.values())):
                if rel.suffix != ".c":
                    continue
                name = str(rel.relative_to(self.root))
                for line in self.lines(name) or []:
                    m = def_re.match(line)
                    if m:
                        self._func_index.setdefault(m.group(1), name)
        return self._func_index.get(function)


def plan(
    edits: list[Edit],
    gen: Tree,
    reference: Tree | None,
    force_manual: bool,
) -> list[Planned]:
    planned: dict[int, Planned] = {}

    # Resolve each edit's scope (function body or whole file) first, so the
    # exact-line idempotence check is scoped to the right function.
    scopes: dict[int, tuple[list[str], tuple[int, int] | None]] = {}
    actual: dict[int, str] = {}
    for edit in edits:
        # Resolve the real file: recorded name first, else wherever the
        # function is actually defined (single-file or renamed layout).
        candidates = [edit.filename]
        if edit.function is not None:
            defining = gen.file_defining(edit.function)
            if defining and defining not in candidates:
                candidates.append(defining)
        resolved = None
        for cand in candidates:
            lines = gen.lines(cand)
            if lines is None:
                continue
            if edit.function is None:
                resolved = (cand, lines, None)
                break
            try:
                found = find_function(lines, edit.function)
            except ValueError as exc:
                planned[edit.index] = Planned(edit, STATUS_FAIL, str(exc))
                resolved = False
                break
            if found is not None:
                resolved = (cand, lines, found)
                break
        if resolved is False:
            continue
        if resolved is None:
            planned[edit.index] = Planned(
                edit, STATUS_FAIL,
                f"{edit.filename} / {edit.function} not found under {gen.root}; "
                f"files present: {', '.join(gen.listing()[:40])}")
            continue
        cand, lines, found = resolved
        actual[edit.index] = cand
        if found is None:
            scopes[edit.index] = (lines, None)
        else:
            start, end = found
            scopes[edit.index] = (lines[start : end + 1], found)

    # Idempotence, multiplicity-aware: identical code recorded k times for
    # the same function needs k occurrences in that function to be present;
    # a partial count is ambiguous and must not be guessed at.
    groups: dict[tuple, list[Edit]] = defaultdict(list)
    for edit in edits:
        if edit.index in scopes:
            groups[(actual[edit.index], edit.function, edit.stripped)].append(edit)
    for group in groups.values():
        scope_lines, _ = scopes[group[0].index]
        occurrences = count_block(scope_lines, group[0].stripped)
        if occurrences >= len(group):
            for edit in group:
                planned[edit.index] = Planned(
                    edit, STATUS_PRESENT,
                    "exact code already present in target scope")
        elif occurrences > 0:
            for edit in group:
                planned[edit.index] = Planned(
                    edit, STATUS_FAIL,
                    f"exact code present {occurrences} of {len(group)} times "
                    "in target scope; partially applied, refusing to guess "
                    "which occurrence is missing")

    for edit in edits:
        if edit.index in planned:
            continue
        lines = gen.lines(actual[edit.index])
        assert lines is not None  # scope resolution already checked
        _, found = scopes[edit.index]

        reasons = manual_reasons(edit)
        if reasons and not force_manual:
            planned[edit.index] = Planned(
                edit, STATUS_MANUAL, "; ".join(reasons))
            continue

        if edit.function is None:
            if not 1 <= edit.line <= len(lines) + 1:
                planned[edit.index] = Planned(
                    edit, STATUS_FAIL,
                    f"recorded line {edit.line} is outside "
                    f"{edit.filename} ({len(lines)} lines)")
                continue
            planned[edit.index] = Planned(
                edit, STATUS_APPLY, "file-scope insertion",
                insert_before=edit.line - 1,
                    actual_file=actual[edit.index])
            continue

        assert found is not None
        start, end = found
        if start == end:
            planned[edit.index] = Planned(
                edit, STATUS_FAIL,
                f"{edit.function} has a one-line body at line {start + 1}; "
                "cannot insert inside it")
            continue

        if reference is not None:
            ref_lines = reference.lines(edit.filename)
            ref_found = None
            if ref_lines is not None:
                try:
                    ref_found = find_function(ref_lines, edit.function)
                except ValueError:
                    ref_found = None
            if ref_found is None:
                planned[edit.index] = Planned(
                    edit, STATUS_FAIL,
                    f"{edit.function} not found in reference "
                    f"{edit.filename}; cannot measure relative offset")
                continue
            relative = edit.line - (ref_found[0] + 1)
            target = (start + 1) + relative
            basis = (f"relative offset {relative:+d} from function start "
                     f"(reference line {edit.line})")
        else:
            target = edit.line
            basis = "recorded absolute line"

        # Inserting before the closing-brace line (target == end + 1) is
        # still inside the function; anything at/before the definition or
        # after the closing brace is the wrong place.
        if not (start + 1 < target <= end + 1):
            hint = ("" if reference is not None else
                    "; supply --reference-gen with the original edited tree "
                    "to replay by relative offset, or apply by hand")
            planned[edit.index] = Planned(
                edit, STATUS_FAIL,
                f"{basis} lands on line {target}, outside {edit.function} "
                f"(lines {start + 1}-{end + 1} in {edit.filename}){hint}")
            continue
        detail = f"insert before line {target} ({basis})"
        if reasons:
            detail += "; MANUAL-REVIEW edit forced: " + "; ".join(reasons)
        planned[edit.index] = Planned(
            edit, STATUS_APPLY, detail, insert_before=target - 1,
            actual_file=actual[edit.index])

    return [planned[edit.index] for edit in edits]


def apply_plans(planned: list[Planned], gen: Tree) -> list[str]:
    """Write all insertions, per file, bottom-up so indices stay valid."""
    by_file: dict[str, list[Planned]] = defaultdict(list)
    for item in planned:
        if item.status == STATUS_APPLY:
            by_file[item.actual_file or item.edit.filename].append(item)
    written = []
    for filename, items in sorted(by_file.items()):
        path = gen.path_of(filename)
        raw = path.read_bytes()
        newline = "\r\n" if b"\r\n" in raw else "\n"
        lines = raw.decode("utf-8", errors="replace").splitlines()
        # Descending insertion point; for a shared point, later edits first
        # so the final order matches the edits file.
        items.sort(key=lambda p: (p.insert_before, p.edit.index), reverse=True)
        for item in items:
            assert item.insert_before is not None
            lines[item.insert_before : item.insert_before] = item.edit.code_lines
        text = newline.join(lines)
        if raw.endswith(b"\n") or raw.endswith(b"\r\n"):
            text += newline
        path.write_bytes(text.encode("utf-8"))
        written.append(filename)
    return written


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("gen_dir", type=Path,
                        help="freshly generated gen/ directory to replay onto")
    parser.add_argument(
        "--edits", type=Path,
        default=Path(__file__).resolve().parent.parent
        / "source" / "gen_hand_edits.txt",
        help="hand-edits record (default: source/gen_hand_edits.txt)")
    parser.add_argument(
        "--reference-gen", type=Path, default=None,
        help="original edited gen/ tree; replay by offset from each "
             "function's start instead of absolute line numbers")
    parser.add_argument("--check", action="store_true",
                        help="report only; write nothing. Exit 0 only if "
                             "every edit is already present.")
    parser.add_argument("--force-manual", action="store_true",
                        help="also insert MANUAL-REVIEW edits (modifications "
                             "of existing lines). Review each one first: "
                             "inserting them can duplicate pushes/branches.")
    args = parser.parse_args(argv)

    if not args.gen_dir.is_dir():
        print(f"ERROR: gen directory not found: {args.gen_dir}", file=sys.stderr)
        return 2
    try:
        edits = parse_edits(args.edits)
    except (OSError, ParseError) as exc:
        print(f"ERROR: cannot parse {args.edits}:\n{exc}", file=sys.stderr)
        return 2

    planned = plan(
        edits,
        Tree(args.gen_dir),
        Tree(args.reference_gen) if args.reference_gen else None,
        args.force_manual,
    )

    tags = {STATUS_PRESENT: "PRESENT", STATUS_APPLY: "APPLY  ",
            STATUS_MANUAL: "MANUAL ", STATUS_FAIL: "FAIL   "}
    for item in planned:
        print(f"[{tags[item.status]}] {item.edit.label()} -- {item.detail}")
    counts = Counter(item.status for item in planned)
    print(f"\n{len(planned)} edits: "
          + ", ".join(f"{counts[s]} {s}" for s in
                      (STATUS_PRESENT, STATUS_APPLY, STATUS_MANUAL, STATUS_FAIL)
                      if counts[s]))

    not_applied = [p for p in planned
                   if p.status in (STATUS_MANUAL, STATUS_FAIL)]
    if args.check:
        pending = [p for p in planned if p.status != STATUS_PRESENT]
        if pending:
            print(f"--check: {len(pending)} edit(s) not present; "
                  "nothing written.")
            return 1
        print("--check: all edits already present; nothing written.")
        return 0
    if not_applied:
        print(f"\nNOTHING WRITTEN: {len(not_applied)} edit(s) could not be "
              "applied safely (listed above as MANUAL/FAIL). Resolve them "
              "by hand or with --reference-gen/--force-manual, then rerun; "
              "already-present edits are skipped, so rerunning is safe.",
              file=sys.stderr)
        return 1
    written = apply_plans(planned, Tree(args.gen_dir))
    if written:
        print(f"Wrote {counts[STATUS_APPLY]} insertion(s) into: "
              + ", ".join(written))
        print("Review the diff before building.")
    else:
        print("Nothing to do: every edit already present.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
