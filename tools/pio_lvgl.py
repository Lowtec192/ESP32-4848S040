# PlatformIO: Die Zeichenroutinen von LVGL (draw/sw) mit -O2 statt -Os übersetzen. Das sind kurze, oft durchlaufene
# Schleifen. Der Rest bleibt auf -Os, denn der Programmcode läuft aus dem PSRAM und der Cache ist klein.
Import("env")  # noqa: F821


def fast(env, node):
    path = node.srcnode().get_path().replace("\\", "/")
    if "/draw/sw/" not in path:
        return node
    flags = [f for f in env.get("CCFLAGS", []) if f != "-Os"] + ["-O2"]
    return env.Object(node, CCFLAGS=flags, CFLAGS=[f for f in env.get("CFLAGS", []) if f != "-Os"])


env.AddBuildMiddleware(fast)  # noqa: F821 – gilt auch für die Bibliotheken, sie übernehmen diese Umgebung
