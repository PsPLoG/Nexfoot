# SPDX-License-Identifier: Apache-2.0
"""Check Nexfoot VM record ids against the JieLi SDK before every build.

All Nexfoot ids live in apps/spp_and_le/examples/trans_data/md400_vm_ids.h,
each tagged with its store:

  @sdk         JieLi VM, reached through md400_preset_storage routing
  @sdk-direct  JieLi VM, called with the SDK syscfg directly (board code)
  @journal     Nexfoot's own journal

Rules (any failure stops the build):
  1. Every id has a store tag, and every FIRST_ID has a COUNT.
  2. No two ids overlap inside one store.
  3. SDK-store ids are below VM_ITEM_MAX_NUM, avoid every id the SDK headers
     define, and stay out of the library band 50-127 (legacy 103-108 only).
  4. Journal ids that fall back to the SDK VM on a miss (JOURNAL_MIGRATED)
     avoid SDK-defined ids, so a miss can never read an SDK record.
  5. Each tag agrees with the routing macros in the same header.
  6. No source passes a bare id number to syscfg_read/syscfg_write or the
     journal, and no MD400_VM_*_ID is defined outside the header.

Run: python tools/vm_id_check.py [--sdk DIR] [--self-test]
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = Path("apps/spp_and_le/examples/trans_data/md400_vm_ids.h")
SDK_HEADERS = (Path("include_lib/system/syscfg_id.h"), Path("apps/spp_and_le/include/user_cfg_id.h"))
SDK_MAKEFILE = Path("apps/spp_and_le/board/bd19/Makefile")
LIBRARY_BAND = range(50, 128)
# SDK-store ids inside the library band that shipped before this check.
LEGACY_BAND_IDS = set(range(103, 109))
# Existing ids that equal an SDK-defined id, with the reason each is safe.
# Never add to this list for new work: pick a free id instead.
LEGACY_SDK_OVERLAPS = {
    **{i: "alarm/mic records; RTC alarm and USB mic are not built" for i in range(1, 13)},
    13: "HiLink is not built", 14: "HiLink is not built",
    17: "LP touch key is not built", 18: "LP touch key is not built",
    **{i: "RCSP/ADV app is not built" for i in range(22, 26)},
    **{i: "Find My (FMNA) is not built; its ids reuse this block" for i in range(32, 36)},
}
# Allowed only while the feature that owns the SDK ids stays out of the build
# (its directory name must not appear in the bd19 Makefile).
CONDITIONAL_OVERLAPS = {
    "sig_mesh": (range(176, 249), "SIG mesh (VM_MESH_NODE_INFO_START, +72) is not built"),
}
BAND_MARKERS = re.compile(r"CFG_(USER_DEFINE|STORE_VM_ONLY|STORE_VM_BIN_BTIF)_(BEGIN|END)$")
ROUTING = ("MD400_VM_JOURNAL_MIGRATED", "MD400_VM_JOURNAL_ONLY", "MD400_VM_JOURNAL_INTERNAL")


def joined_lines(text):
    return re.sub(r"\\\r?\n", " ", text).splitlines()


def parse_header(text):
    """Return (ids, routing, errors). ids: list of (name, store, [values])."""
    errors, singles, counts, routing, ids = [], {}, {}, {}, []
    for line in joined_lines(text):
        m = re.match(r"\s*#define\s+(MD400_VM_\w+)(\(id\))?\s+(.*)$", line)
        if not m:
            continue
        name, is_macro, rest = m.groups()
        comment = re.search(r"/\*(.*?)\*/", rest)
        tag = re.search(r"@(sdk-direct|sdk|journal)\b", comment.group(1)) if comment else None
        value = re.sub(r"/\*.*?\*/", "", rest).strip()
        if is_macro:
            routing[name] = [(int(a), int(b)) for a, b in
                             re.findall(r"\(id\)\s*>=\s*(\d+)\s*&&\s*\(id\)\s*<=\s*(\d+)", value)]
            continue
        if name.endswith("_COUNT"):
            counts[name[:-len("_COUNT")]] = int(value)
            continue
        if not re.fullmatch(r"\d+(\s*,\s*\d+)*", value):
            errors.append(f"{name}: value must be a number or a list of numbers, got {value!r}")
            continue
        if not tag:
            errors.append(f"{name}: missing @sdk, @sdk-direct or @journal tag")
            continue
        singles[name] = (tag.group(1), [int(v) for v in value.split(",")])
    for name, (store, values) in singles.items():
        if name.endswith("_FIRST_ID"):
            base = name[:-len("_FIRST_ID")]
            if base not in counts:
                errors.append(f"{name}: needs {base}_COUNT")
                continue
            values = list(range(values[0], values[0] + counts[base]))
        ids.append((name, store, values))
    for macro in ROUTING:
        if not routing.get(macro):
            errors.append(f"{macro}(id): routing macro missing or unreadable")
    return ids, routing, errors


def parse_sdk_ids(texts):
    """Map each id the SDK headers define to its name. A trailing "(+N)"
    comment, as on VM_MESH_NODE_INFO_START, reserves N more ids."""
    names, spans = {}, {}
    for text in texts:
        for line in joined_lines(text):
            m = re.match(r"\s*#define\s+(\w+)\s+([^/]+?)\s*(//.*)?$", line)
            if not m or BAND_MARKERS.match(m.group(1)):
                continue
            expr = re.sub(r"\b[A-Za-z_]\w*\b",
                          lambda t: str(names[t.group(0)]) if t.group(0) in names else "x", m.group(2))
            if not re.fullmatch(r"[\d\s()+\-]+", expr):
                continue
            names[m.group(1)] = eval(expr, {"__builtins__": {}})
            span = re.search(r"\(\+(\d+)\)", m.group(3) or "")
            if span:
                spans[m.group(1)] = int(span.group(1))
    taken = {}
    for name, value in names.items():
        if not 0 < value < 512:
            continue
        for v in range(value, value + spans.get(name, 0) + 1):
            taken.setdefault(v, name if v == value else f"{name}+{v - value}")
        if name.endswith("_START") and name[:-6] + "_END" in names:
            for v in range(value, names[name[:-6] + "_END"] + 1):
                taken.setdefault(v, name[:-6] + "_*")
    return taken


def in_ranges(value, ranges):
    return any(a <= value <= b for a, b in ranges)


def check_ids(ids, routing, sdk_taken, vm_max, allowed):
    errors, owners = [], {}
    for name, store, values in ids:
        bucket = "journal" if store == "journal" else "sdk"
        for v in values:
            if (bucket, v) in owners:
                errors.append(f"{name}: id {v} already used by {owners[bucket, v]} in the {bucket} store")
            owners[bucket, v] = name
            migrated = in_ranges(v, routing.get(ROUTING[0], []))
            journal = any(in_ranges(v, routing.get(macro, [])) for macro in ROUTING)
            sdk_name = sdk_taken.get(v)
            if bucket == "sdk":
                if v >= vm_max:
                    errors.append(f"{name}: id {v} is not below VM_ITEM_MAX_NUM={vm_max}")
                if v in LIBRARY_BAND and v not in LEGACY_BAND_IDS:
                    errors.append(f"{name}: id {v} is in the SDK library band 50-127")
                if store == "sdk" and journal:
                    errors.append(f"{name}: tagged @sdk but id {v} is routed to the journal")
            elif not journal:
                errors.append(f"{name}: tagged @journal but id {v} is routed to the SDK VM")
            if sdk_name and (bucket == "sdk" or migrated) and v not in allowed:
                errors.append(f"{name}: id {v} is the SDK's {sdk_name}")
    return errors


def bare_id(arg):
    """A bare number, or a number large enough to be an id (249 + host)."""
    arg = arg.strip()
    return bool(re.fullmatch(r"\(?\s*\d+\s*\)?", arg) or
                any(int(x) >= 10 for x in re.findall(r"(?<![\w.])\d+\b", arg)))


def check_sources(root):
    errors = []
    for path in sorted((root / "apps").rglob("*.[ch]")):
        rel = path.relative_to(root).as_posix()
        text = path.read_text(encoding="utf-8", errors="replace")
        for n, line in enumerate(text.splitlines(), 1):
            code = re.sub(r"//.*|/\*.*?\*/", "", line)
            m = re.search(r"\b(syscfg_read|syscfg_write)\s*\(\s*([^,]+),", code)
            if m and bare_id(m.group(2)):
                errors.append(f"{rel}:{n}: {m.group(1)} with a bare id ({m.group(2).strip()}); "
                              "name it in md400_vm_ids.h")
            m = re.search(r"\bmd400_fs_(get|put)\s*\(\s*&store\s*,\s*([^,]+),", code)
            if m and bare_id(m.group(2)):
                errors.append(f"{rel}:{n}: journal access with a bare id; name it in md400_vm_ids.h")
            if path.name != HEADER.name and re.match(r"\s*#define\s+MD400_VM_\w+_ID(_B)?\s", code):
                errors.append(f"{rel}:{n}: VM id defined outside md400_vm_ids.h")
    return errors


def resolve(root, sdk, rel):
    return root / rel if (root / rel).is_file() else sdk / rel


def run_checks(root, sdk, header_text=None, scan_sources=True):
    if header_text is None:
        header_text = (root / HEADER).read_text(encoding="utf-8")
    ids, routing, errors = parse_header(header_text)
    sdk_taken = parse_sdk_ids(resolve(root, sdk, p).read_text(encoding="utf-8", errors="replace")
                              for p in SDK_HEADERS)
    makefile = resolve(root, sdk, SDK_MAKEFILE).read_text(encoding="utf-8", errors="replace")
    vm_max = int(re.search(r"-DVM_ITEM_MAX_NUM=(\d+)", makefile).group(1))
    allowed = dict(LEGACY_SDK_OVERLAPS)
    for feature, (id_range, reason) in CONDITIONAL_OVERLAPS.items():
        if feature in makefile:
            errors.append(f"{feature} is now built, so ids {id_range.start}-{id_range.stop - 1} "
                          f"collide with Nexfoot journal ids ({reason})")
        else:
            allowed.update({v: reason for v in id_range})
    errors += check_ids(ids, routing, sdk_taken, vm_max, allowed)
    if scan_sources:
        errors += check_sources(root)
    return errors, ids


def self_test(root, sdk):
    """The real tree must pass, and each known mistake must add an error."""
    header = (root / HEADER).read_text(encoding="utf-8")
    baseline, _ = run_checks(root, sdk)
    print("real tree: " + ("ok" if not baseline else "; ".join(baseline)))
    title = re.search(r"#define MD400_VM_TITLE_ID[^\n]*", header).group(0)
    cases = {
        "title on SDK 109 (VM_BLE_LOCAL_INFO)": header.replace(title, "#define MD400_VM_TITLE_ID 109 /* @sdk */"),
        "title on journal 250 (DAW app)": header.replace(title, "#define MD400_VM_TITLE_ID 250 /* @journal */"),
        "label on SDK 63 (library band)": header + "\n#define MD400_VM_OLD_LABEL_ID 63 /* @sdk */\n",
        "new SDK id 30 (BLE bonding)": header + "\n#define MD400_VM_NEW_ID 30 /* @sdk */\n",
        "untagged id": header + "\n#define MD400_VM_NEW_ID 253\n",
        "journal tag on an SDK-routed id": header + "\n#define MD400_VM_NEW_ID 140 /* @journal */\n"
                                                    "#define MD400_VM_OTHER_ID 120 /* @journal */\n",
        "range without a count": header + "\n#define MD400_VM_NEW_FIRST_ID 253 /* @journal */\n",
    }
    ok = not baseline
    for label, text in cases.items():
        errors, _ = run_checks(root, sdk, text, scan_sources=False)
        print(("caught " if errors else "MISSED ") + label + (": " + errors[0] if errors else ""))
        ok &= bool(errors)
    for label, line in (("syscfg_read(249 + host, ...)", "    syscfg_read(249 + host, &app, 4);"),
                        ("syscfg_write(109, ...)", "    syscfg_write(109, buf, 12);")):
        m = re.search(r"\b(syscfg_read|syscfg_write)\s*\(\s*([^,]+),", line)
        caught = bare_id(m.group(2))
        print(("caught " if caught else "MISSED ") + "bare id in " + label)
        ok &= caught
    return ok


def main():
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from nexfoot_paths import SDK
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--sdk", type=Path, default=SDK, help="pinned JieLi SDK checkout")
    parser.add_argument("--self-test", action="store_true", help="prove that known mistakes are caught")
    args = parser.parse_args()
    if args.self_test:
        sys.exit(0 if self_test(ROOT, args.sdk) else 1)
    errors, ids = run_checks(ROOT, args.sdk)
    for error in errors:
        print("vm_id_check: " + error, file=sys.stderr)
    if errors:
        sys.exit(1)
    print(f"vm_id_check: {sum(len(v) for _, _, v in ids)} ids in {len(ids)} entries ok")


if __name__ == "__main__":
    main()
