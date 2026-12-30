# PlatformIO pre-build script: FW_VERSION from git, FW_BOARD from the build environment.
# The update server offers <board>.txt (version) and <board>.bin; see tools/publish.sh.
import subprocess

Import("env")

try:
    version = subprocess.check_output(
        ["git", "describe", "--tags", "--always", "--dirty"],
        cwd=env.subst("$PROJECT_DIR"), stderr=subprocess.DEVNULL).decode().strip()
except Exception:
    version = "dev"

env.Append(CPPDEFINES=[
    ("FW_VERSION", env.StringifyMacro(version)),
    ("FW_BOARD", env.StringifyMacro(env.subst("$PIOENV"))),
])
