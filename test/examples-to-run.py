#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
cpp_examples = [
    ("fl-example-basic --numRounds=2 --globalModelBytes=10000 --clientUpdateBytes=10000", "True", "True"),
    ("fl-example-demo --numRounds=20 --globalModelBytes=10000 --clientUpdateBytes=10000", "True", "True"),
    ("fl-example-stragglers --numRounds=2", "True", "True"),
    ("fl-example-hierarchical --numRounds=2 --globalModelBytes=10000 --clientUpdateBytes=10000", "True", "True"),
]
python_examples = []
