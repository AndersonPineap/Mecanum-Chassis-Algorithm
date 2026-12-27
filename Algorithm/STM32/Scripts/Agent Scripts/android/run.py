"""Run existing Kumori Remote JVM classes against the host-only STM32 race model."""
import argparse
import os
from pathlib import Path
import subprocess

here = Path(__file__).resolve().parent
stm32 = here.parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--app", type=Path, default=stm32.parents[2] / "Android.KumoriRemote")
parser.add_argument("--classes", type=Path, help="compiled Android Kotlin classes directory")
parser.add_argument("--stdlib", type=Path, help="kotlin-stdlib JAR")
parser.add_argument("--java", default="java")
parser.add_argument("--model", type=Path, default=here.parent / "build" / ("ultimate.exe" if os.name == "nt" else "ultimate"))
args = parser.parse_args()

build = args.app / "app/build"
pkg = Path("com/example/kumoriremote")
candidates = [args.classes] if args.classes else [
    build / "intermediates/built_in_kotlinc/debug/compileDebugKotlin/classes",
    build / "tmp/kotlin-classes/debug",
]
classes = next((path for path in candidates if (path / pkg / "Pilot.class").is_file()), None)
if not classes:
    parser.error("Pilot.class not found. Supply --classes with an existing Android debug build.")
for name in ("Pilot", "Wire"):
    source = args.app / "app/src/main/java" / pkg / (name + ".kt")
    binary = classes / pkg / (name + ".class")
    if source.is_file() and source.stat().st_mtime > binary.stat().st_mtime:
        parser.error(f"{binary} is older than {source}")
jar = args.stdlib
if not jar:
    cache = Path(os.getenv("GRADLE_USER_HOME", Path.home() / ".gradle"))
    root = cache / "caches/modules-2/files-2.1/org.jetbrains.kotlin/kotlin-stdlib"
    jars = [j for j in root.glob("*/*/kotlin-stdlib-*.jar") if j.name == f"kotlin-stdlib-{j.parents[1].name}.jar"]
    jar = max(jars, key=lambda j: j.stat().st_mtime, default=None)
if not jar or not jar.is_file():
    parser.error("Kotlin runtime not found. Supply --stdlib.")
if not args.model.is_file():
    parser.error(f"host-only model not found at {args.model}")
subprocess.run([args.java, "-cp", os.pathsep.join(map(str, (classes, jar))),
                str(here / "Loopback.java"), str(args.model.resolve())], check=True, timeout=60)
