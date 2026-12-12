"""Generator of FMI-LS-BUS Bus Simulation FMUs."""

try:
    # Written by setuptools-scm from the git tags when the package is built or installed.
    from fmu_bus._version import version as __version__
except ImportError:
    try:
        from importlib.metadata import PackageNotFoundError
        from importlib.metadata import version as _distribution_version
        __version__ = _distribution_version("fmu-bus")
    except (ImportError, PackageNotFoundError):
        # Source tree that was neither built nor installed.
        __version__ = "0.0.dev0"
