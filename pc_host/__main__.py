"""Allow ``python -m pc_host ...`` to reach the CLI."""

from .cli import main

if __name__ == "__main__":
    raise SystemExit(main())