# USBHostMSC includes FS.h without declaring the dependency in this core.
from os.path import join
Import("env")
core = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
env.Append(CPPPATH=[join(core, "libraries", "FS", "src")])
