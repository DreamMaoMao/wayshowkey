#!/usr/bin/env bash

find src -type f \( -name '*.c' -o -name '*.h' \) -print0 |
    xargs -0 clang-format -i
