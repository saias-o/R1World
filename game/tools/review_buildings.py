"""Render the generator's building LODs through the native Saida renderer.

Build native/build_tools.sh and the engine runtime first. The fixture isolates
architecture/materials; game captures remain necessary for streaming and GI.
"""
from __future__ import annotations

import argparse
import html
import json
import os
from pathlib import Path
import subprocess
import tempfile

GAME = Path(__file__).resolve().parents[1]
ROOT = GAME.parent
REVIEW = GAME / "generated/building-review"


def node(kind: str, name: str, identifier: int, **properties):
    return {"type": kind, "name": name, "id": identifier, "enabled": True,
            "children": [], "behaviours": [], **properties}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--variant", default="after")
    parser.add_argument("--models", type=Path, help="Use already exported models, without regenerating them")
    parser.add_argument("--samples", nargs="+", default=["paris", "brick", "timber", "glass"])
    parser.add_argument("--roof-view", action="store_true", help="Elevated view for roofs and rural detail")
    parser.add_argument("--rear-view", action="store_true", help="Inspect the opposite pair of facades")
    parser.add_argument("--camera-pos", help="Inspection camera, x,y,z in metres")
    parser.add_argument("--camera-look", help="Inspection target, x,y,z in metres")
    parser.add_argument("--levels", nargs="+", choices=("near", "mid", "far"), default=["near", "mid", "far"])
    args = parser.parse_args()
    models = args.models.resolve() if args.models else REVIEW / "models"
    if args.models is None:
        subprocess.run([str(GAME / "generated/tools/r1building.exe"), "--game", str(GAME),
                        "--out", str(models)], check=True, stdout=subprocess.DEVNULL)
    report = json.loads((models / "geometry.json").read_text(encoding="utf-8"))
    samples = {entry["name"]: entry for entry in report}
    if set(args.samples) - samples.keys():
        parser.error("unknown samples: " + ", ".join(sorted(set(args.samples) - samples.keys())))
    output = REVIEW / args.variant
    output.mkdir(parents=True, exist_ok=True)
    env = {key.upper(): value for key, value in os.environ.items()}
    env.update(SAIDA_WINDOW_HIDDEN="1", SAIDA_WINDOW_SIZE="1280x960")
    env["PATH"] = "C:/msys64/ucrt64/bin" + os.pathsep + env.get("PATH", "")
    project = {"schema": 1, "version": 1, "name": "Building review", "engineVersion": "1.0.0",
               "mainScene": "generated/building-review/preview.scene", "autoloads": {},
               "runtime": {"maxFps": 0, "vsync": False},
               "rendering": {"autoMeshLods": False, "shadowDistance": 80, "shadowResolution": 2048}}
    settings = {"ambient": [.08, .08, .08], "clearColor": [.25, .35, .5], "giEnabled": False,
                "iblEnabled": True, "iblDiffuseIntensity": .4, "iblSpecularIntensity": .8,
                "skyboxTexture": "assets/skies/qwantani_noon.hdr", "skyboxExposure": 1.,
                "skyboxRotation": .5, "postProcessing": True, "aoEnabled": True,
                "bloomEnabled": False, "autoExposure": False}
    # Keep the project root at the game so the fixture uses exactly its assets.
    with tempfile.NamedTemporaryFile(dir=GAME, prefix="building-review-", suffix=".saidaproj",
                                     mode="w", encoding="utf-8", delete=False) as handle:
        json.dump(project, handle)
        project_path = Path(handle.name)
    try:
        for sample in args.samples:
            height = 180. if sample == "tall" else 20. if sample == "glass" else 18. if sample == "paris" else 9.
            for level in args.levels:
                scene = {"schema": 2, "version": 2, "scene": node("Scene", "Building review", 1,
                    settings=settings)}
                scene["scene"]["children"] = [
                    node("Camera", "Camera", 2, fovDegrees=48, nearZ=.1, farZ=500, active=True),
                    node("LightNode", "Sun", 3, lightType=0, direction=[.5, -.8, .35] if args.rear_view else [-.5, -.8, -.35],
                         color=[1., .95, .88], intensity=2.4, castShadows=True),
                    node("MeshNode", "Ground", 4, mesh=1, shader="lit", baseColor=[.18, .18, .18, 1],
                         roughness=.95, transform={"position": [0, -.15, 0], "scale": [150, .2, 150],
                                                   "rotation": [0, 0, 0, 1]}),
                    node("Node", "Building", 5, importedFrom=(models / f"{sample}-{level}.glb").relative_to(GAME).as_posix()),
                ]
                (REVIEW / "preview.scene").write_text(json.dumps(scene), encoding="utf-8")
                shot = output / f"{sample}-{level}.png"
                eye = "13,11,16" if args.roof_view else f"{height*.95},{height*.38},{height*1.45}"
                aim = "0,4.6,0" if args.roof_view else f"0,{height*.4},0"
                if args.rear_view:
                    eye, aim = "-13,12,-16", "0,4.5,0"
                eye, aim = args.camera_pos or eye, args.camera_look or aim
                with (output / f"{sample}-{level}.log").open("w", encoding="utf-8") as log:
                    subprocess.run([str(ROOT / "engine/build-rel/bin/SaidaEngineRuntime.exe"),
                        "--project", str(project_path), "--screenshot", str(shot), "--after-frames", "120",
                        "--camera-pos", eye, "--camera-look", aim], cwd=GAME, env=env,
                        stdout=log, stderr=subprocess.STDOUT, check=True)
                if not shot.is_file():
                    raise RuntimeError(f"renderer produced no image: {shot}")
                if "[error]" in (output / f"{sample}-{level}.log").read_text(encoding="utf-8"):
                    raise RuntimeError(f"renderer logged an error: {sample}-{level}.log")
    finally:
        project_path.unlink()
    rows = []
    for sample in args.samples:
        cells = []
        for level in args.levels:
            count = samples[sample][level]
            cells.append(f'<td><img width="420" src="{sample}-{level}.png"><p>{level}: '
                         f'{count["triangles"]} triangles, {count["vertices"]} vertices</p></td>')
        rows.append(f'<tr><th>{html.escape(sample)}</th>{"".join(cells)}</tr>')
    (output / "index.html").write_text('<!doctype html><meta charset="utf-8"><title>Building LOD review</title>'
        '<style>body{background:#222;color:#eee;font:16px system-ui}table{border-collapse:collapse}'
        'td,th{padding:8px;border:1px solid #555}img{max-width:30vw}</style>'
        '<h1>Building LOD review</h1><p>Native Vulkan renderer; fixed lighting; GI off. '
        'This fixture does not qualify game performance.</p><table>' + "".join(rows) + '</table>', encoding="utf-8")
    print(output / "index.html")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
