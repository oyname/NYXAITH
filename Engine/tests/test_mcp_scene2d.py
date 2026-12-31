"""Visible MCP regression check using fresh example copies and an isolated editor profile."""
import argparse
import http.client
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import time


def check(launcher, backend, folder, example):
    folder.mkdir(parents=True)
    project = folder / example
    source = Path(__file__).resolve().parents[2] / "Examples/projects" / example
    scenes = {}
    for path in sorted((source / "Assets/Scenes").glob("*.json")):
        data = json.loads(path.read_text(encoding="utf-8-sig"))
        for entity in data["entities"]:
            parts = {c["type"]: c for c in entity["components"]}
            if "Camera2DComponent" in parts:
                scenes[path.stem] = (parts["NameComponent"]["name"], parts["Camera2DComponent"]["virtualWidth"])
                break
    if not scenes:
        raise ValueError(f"No 2D scenes in {source}")
    shutil.copytree(source, project, ignore=shutil.ignore_patterns(".*", "shader-bin", "Build"))
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    command = [launcher] + ([] if backend == "vulkan" else [backend]) + ["--mcp-edit", str(port)]
    env = dict(os.environ, LOCALAPPDATA=str(folder), APPDATA=str(folder), TMP=str(folder), TEMP=str(folder),
               XDG_CONFIG_HOME=str(folder), KROM_VISIBLE_TEST_CACHE="1")
    print("Visible test", backend, project, port, flush=True)
    process = subprocess.Popen(command, cwd=launcher.parent, env=env)

    def call(tool, **args):
        # First use of a large project on DX11 can compile shaders synchronously.
        timeout = 3600 if tool in ("project_open", "scene_open") else 120
        conn = http.client.HTTPConnection("127.0.0.1", port, timeout=timeout)
        body = dict(jsonrpc="2.0", id=1, method="tools/call", params=dict(name=tool, arguments=args))
        conn.request("POST", "/mcp", json.dumps(body), {"Content-Type": "application/json"})
        response = json.loads(conn.getresponse().read())["result"]
        if response.get("isError"):
            raise RuntimeError(response)
        return json.loads(response["content"][0]["text"])

    def click(x, y):
        return call("viewport_mouse", steps=[dict(x=x, y=y, left=True, frames=3), dict(x=x, y=y, frames=3)])

    def verify(label, dirty):
        state = call("editor_status")
        print(state["scene"], label, state["gameView"], "modified", state["sceneModified"], flush=True)
        if Path(state["project"]) != project or state["scene"] != scene or state["sceneModified"] != dirty:
            raise RuntimeError(state)
        return state

    deadline = time.monotonic() + 90
    while True:
        try:
            status = call("editor_status")
            break
        except ConnectionRefusedError:
            if time.monotonic() > deadline or process.poll() is not None:
                raise
            time.sleep(.2)
    if status["projectLoaded"] or status["backend"] != backend.replace("dx", "directx"):
        raise RuntimeError(status)
    call("project_open", path=str(project))
    for scene, (camera, original) in scenes.items():
        call("scene_open", name=scene)
        time.sleep(1)
        verify("initial", False)
        # Standard editor layout, default scale. Check the game view actually rendered.
        click(448, 75)
        time.sleep(.5)
        if verify("game", False)["gameView"]["width"] < 2:
            raise RuntimeError("Game tab not visible")
        click(365, 75)
        if verify("viewport", False)["sceneView"]["width"] < 2:
            raise RuntimeError("Scene tab not visible")
        for width in (original + 160, original):
            call("entity_set", name=camera, component="Camera2DComponent", fields={"virtualWidth": width})
            verify("virtualWidth="+str(width), width != original)
    picture = call("screenshot", view="window", maxWidth=320)
    try:
        click(picture["sourceWidth"] - 19, 13)
    except http.client.RemoteDisconnected:
        pass
    if process.wait(timeout=20):
        raise RuntimeError("Editor did not exit cleanly")
    print("PASS", backend, flush=True)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--launcher", type=Path, required=True)
    cli.add_argument("--backend", choices=("vulkan", "dx11", "dx12"), required=True)
    cli.add_argument("--out", type=Path, required=True)
    cli.add_argument("--example", choices=("WebBounce", "WebOrbit", "DemoProject"), default="WebBounce")
    options = cli.parse_args()
    check(options.launcher.resolve(), options.backend, options.out.resolve(), options.example)
