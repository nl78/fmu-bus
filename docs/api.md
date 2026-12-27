# Python API

The generator can be used from Python, without the command line:

```python
from fmu_bus.description import parse
from fmu_bus.generator import generate

description = parse({"name": "Powertrain", "bus": "CAN", "nodes": ["Engine", "Gearbox"]})
generate(description, "Powertrain.fmu")
```

And a network database imported as a description (extra `import`):

```python
from fmu_bus.importer import import_database

data, warnings = import_database("vehicle.arxml", cluster="Powertrain")
generate(parse(data), "Powertrain.fmu")
```

## Description

::: fmu_bus.description.parse

::: fmu_bus.description.load

::: fmu_bus.description.Description
    options:
      members: false

::: fmu_bus.description.DescriptionError

## Generator

::: fmu_bus.generator.generate

::: fmu_bus.generator.runtime_binaries

::: fmu_bus.generator.GeneratorError

## Import

::: fmu_bus.importer.import_database

::: fmu_bus.importer.clusters

::: fmu_bus.importer.select

::: fmu_bus.importer.description

::: fmu_bus.importer.Cluster

::: fmu_bus.importer.DatabaseError
