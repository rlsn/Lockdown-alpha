"""Validate the selected native rule tests, or plan a run.

A full run must report exactly REQUIRED_TESTS, the Lockdown.Rules tests the native source registers. A run narrowed by
path prefixes (--prefix) is a development aid and
never a gate. A run that only leaves out IMPORT_TESTS (--skip-import) is a gate only where CIChangeScope.py found no
change to their inputs. Runs without IMPORT_TESTS use the small runtime fixture profile instead of generating every
import mutation case.
"""

import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SUITE = "Lockdown.Rules"


REGISTRATION = re.compile(r'IMPLEMENT_\w+_AUTOMATION_TEST\s*\(\s*\w+\s*,\s*"(Lockdown\.Rules\.[^"]+)"')


def registered_tests(root=ROOT):
    """Every Lockdown.Rules test registered in the native source, as written in its registration macro."""
    names = []
    for source in sorted((Path(root) / "Source").rglob("*.cpp")):
        names.extend(REGISTRATION.findall(source.read_text(encoding="utf-8-sig")))
    return names


# The gate is every test the source registers: a test that is registered but does not run (compiled out, failed to
# register, crashed the queue) fails the report. New tests need no listing here.
REQUIRED_TESTS = frozenset(registered_tests())


# The data-import group: each test imports the exported fixture cases through the native importer and together they
# take most of a full run. CIChangeScope.py decides from the changed files whether a change can affect them.
IMPORT_TESTS = frozenset(
    {
        "Lockdown.Rules.DemoContent.AtomicAssetRoundTrip",
        "Lockdown.Rules.DemoContent.StrictRefusal",
        "Lockdown.Rules.DemoContent.TypedProjection",
        "Lockdown.Rules.DemoWorld.AtomicAssetRoundTrip",
        "Lockdown.Rules.DemoWorld.TypedProjection",
    }
)
assert IMPORT_TESTS <= REQUIRED_TESTS


def fixture_profile(selected):
    """Only the import tests need the complete valid/refusal fixture matrix."""
    return "full" if frozenset(selected) & IMPORT_TESTS else "runtime"

# UE keeps its whole command line in a fixed buffer (16384 characters); stay well inside it.
MAX_FILTER_CHARS = 8000


def check_registrations(root=ROOT):
    """Each test path may be registered once; UE would run only one of two same-named registrations."""
    names = registered_tests(root)
    duplicates = sorted({name for name in names if names.count(name) > 1})
    if duplicates:
        raise ValueError(f"Native rule tests registered more than once: {duplicates}")


def select_tests(prefixes=(), skip_import=False):
    """The required tests a run must report: those under any of `prefixes` (all when none), less IMPORT_TESTS when
    `skip_import`."""
    for prefix in prefixes:
        if not isinstance(prefix, str) or not (prefix == SUITE or prefix.startswith(SUITE + ".")) \
                or re.search(r"[\s+^$,\"]", prefix):
            raise ValueError(f"Filter must be a plain {SUITE} test path prefix: {prefix!r}")
        if not any(name.startswith(prefix) for name in REQUIRED_TESTS):
            raise ValueError(f"Filter {prefix} matches no required test")
    selected = frozenset(
        name for name in REQUIRED_TESTS
        if (not prefixes or any(name.startswith(prefix) for prefix in prefixes))
        and not (skip_import and name in IMPORT_TESTS)
    )
    if not selected:
        raise ValueError("The filter leaves no test to run")
    return selected


def automation_filter(selected):
    """The `Automation RunTests` argument that runs exactly `selected`. UE matches each '+'-joined term against the full
    test path: '^' anchors it at the start and '$' at the end. A whole name group is one term when it leaves nothing
    out."""
    selected = frozenset(selected)
    if not selected <= REQUIRED_TESTS:
        raise ValueError(f"Not required tests: {sorted(selected - REQUIRED_TESTS)}")
    if selected == REQUIRED_TESTS:
        return SUITE
    left_out = REQUIRED_TESTS - selected
    terms = set()
    head = len(SUITE) + 1
    for name in selected:
        # The shortest prefix of the path that no left-out test shares ('^' + prefix), or the whole name ('^name$') when
        # every shorter prefix also starts a left-out test. A dotted name group is just one such prefix.
        term = f"^{name}$"
        for end in range(head + 1, len(name) + 1):
            prefix = name[:end]
            if not any(other.startswith(prefix) for other in left_out):
                term = "^" + prefix
                break
        terms.add(term)
    # A term already covered by a shorter selected prefix adds nothing.
    prefixes = sorted(term[1:] for term in terms if not term.endswith("$"))
    terms = {term for term in terms
             if not any(term[1:].rstrip("$") != prefix and term[1:].rstrip("$").startswith(prefix) for prefix in prefixes)}
    result = "+".join(sorted(terms))
    if len(result) > MAX_FILTER_CHARS:
        raise ValueError(f"The test filter needs {len(result)} characters, more than the {MAX_FILTER_CHARS} allowed")
    return result


def failure_details(report, max_tests=20, max_errors=5):
    """Name each unsuccessful test with its first errors so a gate log identifies the failure without the artifact."""
    lines = []
    tests = [test for test in report.get("tests") or [] if isinstance(test, dict) and test.get("state") != "Success"]
    for test in tests[:max_tests]:
        lines.append(f"  {test.get('fullTestPath', '<unnamed>')} [{test.get('state', 'unknown')}]")
        errors = [entry for entry in test.get("entries") or []
                  if isinstance(entry, dict) and (entry.get("event") or {}).get("type") == "Error"]
        for entry in errors[:max_errors]:
            where = entry.get("filename") or ""
            if where and entry.get("lineNumber"):
                where = f" ({Path(where).name}:{entry['lineNumber']})"
            elif where:
                where = f" ({Path(where).name})"
            lines.append(f"    {entry['event'].get('message', '').strip()}{where}")
        if len(errors) > max_errors:
            lines.append(f"    ... {len(errors) - max_errors} more errors")
    if len(tests) > max_tests:
        lines.append(f"  ... {len(tests) - max_tests} more unsuccessful tests")
    return "\n" + "\n".join(lines) if lines else ""


def check_report(report, expected=REQUIRED_TESTS):
    if not isinstance(report, dict):
        raise ValueError("Automation report must be an object")
    for field in ("failed", "notRun", "inProcess", "succeeded"):
        value = report.get(field)
        if isinstance(value, float) and value.is_integer():
            value = int(value)
        if type(value) is not int or value < 0:
            raise ValueError(f"Missing or invalid automation counter: {field}")
        if field != "succeeded" and value:
            raise ValueError(f"Automation has {field} tests: {value}{failure_details(report)}")
    tests = report.get("tests")
    if not isinstance(tests, list):
        raise ValueError("Missing or invalid automation test results")
    seen = set()
    for test in tests:
        if not isinstance(test, dict):
            raise ValueError("Invalid automation test result")
        name = test.get("fullTestPath")
        if not isinstance(name, str) or not name:
            raise ValueError("Automation result has no fullTestPath")
        if name in seen:
            raise ValueError(f"Duplicate automation result: {name}")
        seen.add(name)
        if test.get("state") != "Success":
            raise ValueError(f"Automation test did not succeed: {name}{failure_details(report)}")
    missing = expected - seen
    unexpected = seen - expected
    if missing or unexpected:
        raise ValueError(
            "Automation test set differs from the required registrations; "
            f"missing={sorted(missing)}, unexpected={sorted(unexpected)}"
        )
    return len(seen)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("report", type=Path, nargs="?", help="automation index.json to check")
    parser.add_argument("--prefix", action="append", default=[], help="only tests whose path starts with this; repeatable")
    parser.add_argument("--skip-import", action="store_true", help="leave out the data-import group")
    parser.add_argument("--plan", action="store_true", help="print the automation filter as JSON instead of checking")
    args = parser.parse_args()
    if bool(args.plan) == bool(args.report):
        parser.error("give either a report or --plan")
    try:
        expected = select_tests(args.prefix, args.skip_import)
        check_registrations()
        if args.plan:
            print(json.dumps({"filter": automation_filter(expected), "count": len(expected),
                              "required": len(REQUIRED_TESTS), "partial": bool(args.prefix),
                              "skipped_import": sorted(IMPORT_TESTS - expected) if args.skip_import else [],
                              "fixture_profile": fixture_profile(expected)}))
            return
        with args.report.open(encoding="utf-8-sig") as stream:
            count = check_report(json.load(stream), expected)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Invalid rule report {args.report or 'plan'}: {error}\n")
    if args.prefix:
        print(f"PARTIAL RUN, NOT A GATE: {count} of {len(REQUIRED_TESTS)} required native rule tests succeeded "
              f"(filter {' '.join(args.prefix)}).")
    elif args.skip_import:
        print(f"All {count} required native rule tests outside the data-import group succeeded; "
              f"the {len(IMPORT_TESTS)} data-import tests did not run.")
    else:
        print(f"All {count} required native rule tests succeeded.")


if __name__ == "__main__":
    main()
