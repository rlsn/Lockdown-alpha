# Local Python Runner

Project binding: [configuration](Config/runner.json).
API and binding precedence: [tools](Content/Python/local_python_runner/tools.py).
Execution validation and request deduplication: [runner](Content/Python/local_python_runner/core.py).

For machine-specific bindings, copy `Config/runner.json` to the ignored `Config/runner.local.json`.
Run trusted scripts only: the entry-file hash does not cover imported dependencies.
