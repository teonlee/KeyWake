# PlatformIO pre-script.
# SPDX-License-Identifier: Apache-2.0
from os.path import join

Import("env")  # noqa: F821

# USBHostMSC includes FS.h without declaring the dependency in this core.
core = env.PioPlatform().get_package_dir("framework-arduinoespressif32")  # noqa: F821
env.Append(CPPPATH=[join(core, "libraries", "FS", "src")])  # noqa: F821

# Keep build-machine paths (home directory, user name) out of the firmware:
# __FILE__ strings in core asserts would otherwise embed absolute paths.
for path, alias in ((env.subst("$PROJECT_CORE_DIR"), "pio"),  # noqa: F821
                    (env.subst("$PROJECT_DIR"), "keywake")):  # noqa: F821
    env.Append(CCFLAGS=["-ffile-prefix-map=%s=%s" % (path, alias)])  # noqa: F821
