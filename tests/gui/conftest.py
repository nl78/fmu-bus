import locale
import os

import pytest

# The GUI tests run without a display.
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")


@pytest.fixture(autouse=True)
def c_numeric_locale():
    """QApplication sets the locale of the user (setlocale(LC_ALL, "")): the numbers of the messages of the runtime
    would get a decimal comma in the tests that run after the GUI tests, in the same process."""
    yield
    locale.setlocale(locale.LC_NUMERIC, "C")
