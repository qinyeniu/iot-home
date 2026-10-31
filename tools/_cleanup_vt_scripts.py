#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"Remove temporary check/fix scripts."
import os

root = r"C:\Users\HJB\Documents\iot-home"
for name in ["_check_vt.py", "_fix_vt.py"]:
    p = os.path.join(root, "tools", name)
    if os.path.exists(p):
        os.remove(p)
        print("removed", p)

