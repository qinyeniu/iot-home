import os
for p in [r"C:\Users\HJB\Documents\iot-home\firmware\gateway\build\.ninja_log",
          r"C:\Users\HJB\Documents\iot-home\firmware\gateway\build\.ninja_deps"]:
    if os.path.exists(p):
        os.remove(p)
        print("removed", p)
    else:
        print("not present", p)
