#!/usr/bin/env python3
"""Check the shipped SCR resource graph without running the engine interpreter.

Usage: python tools/check_scr.py --data /path/to/ZOMBI/Data
"""

import argparse
from pathlib import Path

from zombi.bfz import BfzLibrary
from zombi.resource import Resource
from zombi.scr import (read_instance, read_model, read_procedure_list,
                       read_rule_list, read_script_function)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", type=Path, required=True)
    args = parser.parse_args()
    library = BfzLibrary(args.data)
    counts = {".eru": 0, ".mdl": 0, ".ins": 0, ".efg": 0, ".efl": 0, ".efc": 0}
    for key, locations in library._by_key.items():
        suffix = Path(locations[0][1].name).suffix.lower()
        if suffix not in counts:
            continue
        resource = Resource(library.read(key))
        {".eru": read_rule_list, ".mdl": read_model, ".ins": read_instance,
         ".efg": read_procedure_list, ".efl": read_procedure_list,
         ".efc": read_script_function}[suffix](resource)
        counts[suffix] += 1
    assert counts == {".eru": 36, ".mdl": 23, ".ins": 23,
                      ".efg": 15, ".efl": 3, ".efc": 6}, counts

    instance = read_instance(Resource(library.read(0x5F10C6AF)))
    model = read_model(Resource(library.read(instance.model_key)))
    assert model.rule_lists == (0x5F10C6B1, 0x5F10C6B3, 0x95D01700)
    assert model.init_functions[0] == 0x5F10C6B6
    assert len(instance.variables.entries) == 4
    rules = read_rule_list(Resource(library.read(model.rule_lists[0])))
    assert len(rules.rules) == 12
    assert {r.name for r in rules.rules} >= {"Thunder_Start", "Lighting_cycle", "PlaySound_Lighting"}
    assert len(read_rule_list(Resource(library.read(model.rule_lists[1]))).rules) == 4
    init = read_script_function(Resource(library.read(model.init_functions[0])))
    assert init.name == "SCR_MBukPaBF_Topo_GEN_init" and len(init.nodes) == 159
    print("SCR resources: 36 rule lists, 23 models, 23 instances, 24 code libraries/functions; Front Gates thunder graph valid")


if __name__ == "__main__":
    main()
