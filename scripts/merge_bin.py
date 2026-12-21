# PlatformIO post-script: merge bootloader + partitions + boot_app0 + app into
# one factory image for ESP Web Tools (flashed at offset 0).
#   ESP32-S3 layout: 0x0 bootloader, 0x8000 partitions, 0xe000 boot_app0,
#                    0x10000 firmware
# Output: docs/firmware/<custom_factory_name>.factory.bin
# Uses the esptool bundled with the platform (the same one `pio run -t upload`
# uses); offsets come from the platform's own FLASH_EXTRA_IMAGES list.
# SPDX-License-Identifier: Apache-2.0
import os
import subprocess

Import("env")  # noqa: F821


def merge_factory(source, target, env):
    project = env.subst("$PROJECT_DIR")
    name = env.GetProjectOption("custom_factory_name", env.subst("$PIOENV"))
    out_dir = os.path.join(project, "docs", "firmware")
    os.makedirs(out_dir, exist_ok=True)
    out = os.path.join(out_dir, name + ".factory.bin")
    app = str(target[0])
    board = env.BoardConfig()
    cmd = [
        env.subst("$OBJCOPY"),
        "--chip", board.get("build.mcu", "esp32s3"),
        "merge-bin", "-o", out,
        "--flash-mode", env.subst("${__get_board_flash_mode(__env__)}"),
        "--flash-freq", env.subst("${__get_board_f_image(__env__)}"),
        "--flash-size", board.get("upload.flash_size", "4MB"),
    ]
    images = [(off, env.subst(path)) for off, path in env.get("FLASH_EXTRA_IMAGES", [])]
    offsets = {int(off, 16) for off, _ in images}
    missing = {0x0, 0x8000, 0xE000} - offsets
    if missing:
        raise SystemExit("merge_bin: platform did not provide images at %s"
                         % ", ".join(hex(m) for m in sorted(missing)))
    for off, path in images:
        cmd += [off, path]
    cmd += [env.subst("$ESP32_APP_OFFSET"), app]
    print("merge_bin: " + " ".join(os.path.relpath(c, project) if os.path.isabs(c) else c
                                    for c in cmd[1:]))
    subprocess.check_call(cmd)
    print("merge_bin: wrote %s (%d bytes)" % (os.path.relpath(out, project), os.path.getsize(out)))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_factory)  # noqa: F821
