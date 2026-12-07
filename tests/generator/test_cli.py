import pytest

from fmu_bus import __version__
from fmu_bus.cli import main


def test_version(capsys):
    with pytest.raises(SystemExit) as error:
        main(["--version"])
    assert error.value.code == 0
    assert capsys.readouterr().out.strip() == f"fmu-bus {__version__}"
