"""PC-side host tools for the portable single-lead ECG monitor.

Modules are split by concern and depend only on the Python standard library
except :mod:`pc_host.ble_receiver`, which imports ``bleak`` lazily so the
protocol and SD offline paths keep working without third-party packages.
"""

__version__ = "0.1.0"