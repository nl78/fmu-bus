"""The networks of the demo: the Network FMUs of fmi-ls-bus-examples (demo/nodes/original, compiled from their sources
by the toolbox) with the buses of fmu-bus, in FMU Containers simulated by FMPy.

Needs the extra `integration`, a C compiler and the runtime installed in the package (cmake --install <build dir>).
"""
import shutil
import sys
from pathlib import Path

import pytest

from fmu_bus.generator import runtime_binaries

pytest.importorskip("fmu_manipulation_toolbox")
pytest.importorskip("fmpy")

if not runtime_binaries():
    pytest.skip("the runtime is not installed in the package (cmake --install)", allow_module_level=True)
if not any(shutil.which(compiler) for compiler in ("cc", "gcc", "clang", "cl")):
    pytest.skip("no C compiler for the nodes of the demo", allow_module_level=True)

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "demo"))
import build  # noqa: E402 - demo/build.py

# Frames transmitted and received by the nodes. FlexRay: the last two frames are transmitted after the last cycle.
EXPECTED = {
    "can": (12, 12), "can-ideal": (12, 12),
    "lin": (12, 12), "lin-ideal": (12, 12),
    "ethernet": (12, 12), "ethernet-ideal": (12, 12),
    "flexray": (110, 108), "flexray-ideal": (110, 108),
}


@pytest.fixture(scope="module")
def nodes(tmp_path_factory):
    directory = tmp_path_factory.mktemp("nodes")
    for name, original in build.NODES.items():
        build.build_node(name, original, directory)
    return directory


@pytest.mark.parametrize("name", sorted(build.NETWORKS))
def test_network_of_the_demo(name, nodes, tmp_path, monkeypatch):
    monkeypatch.setattr(build, "BUILD", tmp_path)
    shutil.copytree(nodes, tmp_path / "nodes")
    for directory in ("buses", "networks"):
        (tmp_path / directory).mkdir()
    network = build.NETWORKS[name]
    build.build_bus(network["bus"], tmp_path / "buses")
    container = build.assemble(name, network, tmp_path / "networks")
    result = build.simulate(name, network, container)
    assert result["error"] == ""
    assert result["bus errors"] == 0
    assert (result["transmitted"], result["received"]) == EXPECTED[name]
