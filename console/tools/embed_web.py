"""Сжимает web/index.html (gzip) и кладёт в src/web_index.h как массив для PROGMEM.
Запускается PlatformIO автоматически перед сборкой; вручную: python tools/embed_web.py"""
import gzip, os

def run(project_dir):
    src = os.path.join(project_dir, "web", "index.html")
    dst = os.path.join(project_dir, "src", "web_index.h")
    data = gzip.compress(open(src, "rb").read(), compresslevel=9, mtime=0)
    lines = []
    for i in range(0, len(data), 16):
        lines.append("  " + ",".join("0x%02x" % b for b in data[i:i + 16]) + ",")
    out = ("// АВТОГЕНЕРАЦИЯ из web/index.html (tools/embed_web.py) — не редактировать\n#pragma once\n#include <Arduino.h>\n"
           "static const size_t WEB_INDEX_GZ_LEN = %d;\nstatic const uint8_t WEB_INDEX_GZ[] PROGMEM = {\n%s\n};\n" % (len(data), "\n".join(lines)))
    if not os.path.exists(dst) or open(dst).read() != out:
        open(dst, "w").write(out)
    print("web_index.h: %d байт (gzip)" % len(data))

try:
    Import("env")  # запуск из PlatformIO
    run(env.subst("$PROJECT_DIR"))
except NameError:
    run(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
