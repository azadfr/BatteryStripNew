"""From the source directory run python3 tests/interop.py on Linux with JDK 17+ and libssl-dev."""
from pathlib import Path
from subprocess import run, Popen, PIPE
Path("out").mkdir(exist_ok=True)
run(["g++","-std=c++17","-Wall","-Wextra","-Werror","-DWT_LOOPBACK_TEST",
     "tests/transport_tests.cpp","src/transport.cpp","-lcrypto","-o","out/loopback"],check=True)
run(["java","-m","jdk.compiler/com.sun.tools.javac.Main","-encoding","UTF-8","-d","out",
     "android/app/src/main/java/cn/wirelesstray/mobile/Protocol.java","tests/Loopback.java"],check=True)
with Popen(["out/loopback"],stdout=PIPE,text=True) as proc:
    try:
        print(proc.stdout.readline().strip())
        if proc.stdout.readline().strip()!="READY":
            raise RuntimeError("UDP listener not ready")
        run(["java","-cp","out","cn.wirelesstray.mobile.Loopback"],check=True,timeout=20)
        if proc.wait(timeout=5)!=0:
            raise RuntimeError("Incorrect received levels")
    finally:
        if proc.poll() is None:
            proc.terminate()
