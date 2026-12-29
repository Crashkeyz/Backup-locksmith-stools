# PlatformIO post-build script: copy the flash images next to the web flasher page.
Import("env")

import shutil
from pathlib import Path


def copy_images(source, target, env):
    build_dir = Path(env.subst("$BUILD_DIR"))
    out_dir = Path(env.subst("$PROJECT_DIR")) / "flasher"
    out_dir.mkdir(parents=True, exist_ok=True)
    # ESP32-S3 flash layout: bootloader at 0x0, partition table at 0x8000,
    # OTA data at 0xe000, application at 0x10000.
    for name in ("bootloader.bin", "partitions.bin", "boot_app0.bin", "firmware.bin"):
        src = build_dir / name
        if not src.exists() and name == "boot_app0.bin":
            # PlatformIO does not copy boot_app0.bin into the build dir for Arduino ESP32.
            framework_dir = Path(env.subst("$PROJECT_PACKAGES_DIR")) / "framework-arduinoespressif32"
            src = framework_dir / "tools" / "partitions" / "boot_app0.bin"
        if src.exists():
            shutil.copyfile(src, out_dir / name)
            print("[locksmith-tools] copied %s to flasher/%s" % (name, name))
        else:
            print("[locksmith-tools] missing build image: %s" % name)


env.AddPostAction("$BUILD_DIR/firmware.bin", copy_images)
