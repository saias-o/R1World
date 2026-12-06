"""Photographic Korea audit using the existing runtime capture API.

Build with Play.ps1 -BuildOnly first. No game/generator changes are required.
python tools/capture_korea.py [--only kr-bukchon] [--offline]

Each view of `korea_views.json` is captured at the photograph's position,
heading, focal length, date and estimated weather, beside the photograph
(docs/KOREA_UPDATE.md). A capture whose log reports an error or provisional
observations is refused, never shown as if it were complete -- except the
police patrol's own refusal to place a car where no road comes near the
player (a temple court, a park): it says nothing about the picture, so it is
recorded and shown beside it instead.
"""
import argparse
import hashlib
import html
import json
import os
from pathlib import Path
import subprocess

from capture_rural_references import GAME, capture_args

VIEWS = json.loads(Path(__file__).with_name("korea_views.json").read_text(encoding="utf-8"))
ROOT = GAME / "generated/korea-update"


def report():
    esc = html.escape
    cards = []
    for view in VIEWS:
        key = view["key"]
        figures = [f'<figure><img src="{esc(view["image"])}"><figcaption>Photographie · '
                   f'<a href="{esc(view["reference"])}">{esc(view["author"])}</a> · {view["license"]}</figcaption></figure>']
        record = ROOT / "captures" / (key + ".json")
        data = json.loads(record.read_text(encoding="utf-8")) if record.exists() else {}
        same_view = all(data.get(k) == view.get(k) for k in
                        ("camera", "heading", "pitch", "local", "weather", "focal35", "size", "reference"))
        if data.get("verified") and same_view:
            noted = " · patrouille de police sans route proche (sans effet sur l'image)" if data.get("notes") else ""
            figures.append(f'<figure><img src="captures/{key}.png"><figcaption>R1World · '
                           f'<a href="captures/{key}.json">paramètres</a> · '
                           f'<a href="captures/{key}.log">journal</a>{noted}</figcaption></figure>')
        else:
            reason = "capture complète non disponible"
            if data and not same_view:
                reason = "ancienne caméra écartée"
            elif any("GeometryRegistry" in p for p in data.get("problems", [])):
                reason = "capacité géométrique dépassée ; capture refusée"
            elif any("asset memory budget" in p for p in data.get("problems", [])):
                reason = "textures refusées par le budget mémoire ; capture refusée"
            elif any("data timeout" in p for p in data.get("problems", [])):
                reason = "tuiles non cuites à temps (mémoire de l'hôte) ; capture refusée"
            detail = f' · <a href="captures/{key}.json">diagnostic</a>' if record.exists() else ''
            figures.append(f'<figure class="missing">{reason}{detail}</figure>')
        cards.append(f'<article><h2>{esc(view["village"])}</h2><p>{esc(view["note"])}</p>'
                     f'<p>{esc(view["bearing"])} {esc(view["optics"])}</p>'
                     f'<p>GPS {view["camera"][1]:.6f}, {view["camera"][0]:.6f} · cap {view["heading"]:.1f}° · '
                     f'{view["local"]}</p><div class="grid">{"".join(figures)}</div></article>')
    page = '''<!doctype html><html lang="fr"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>R1World — Korea update</title><style>
body{background:#101719;color:#e9e8df;margin:0;font:16px/1.5 system-ui}main{max-width:1800px;margin:auto;padding:32px}
h1{font-size:38px;margin-bottom:8px}p{color:#bec7c5;max-width:1100px}article{border-top:1px solid #384441;padding:24px 0}
.grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px}figure{margin:0;background:#070b0c}
img{width:100%;height:480px;object-fit:contain;display:block}figcaption,.missing{padding:12px}a{color:#b0d8c0}
@media(max-width:900px){.grid{grid-template-columns:1fr}main{padding:16px}}
</style><main><h1>Korea update</h1><p>Photographies localisées et captures du jeu aux mêmes coordonnées,
cap, focale, date et météo estimée. Quand la fiche ne publie pas la position de l'appareil, elle est
reconstituée d'après le cadrage et la fiche le dit. Hauteur de l'appareil et inclinaison estimées.
Les photos restent hébergées par Wikimedia Commons, avec leur attribution.</p>
<p>La comparaison porte sur les monuments (docs/KOREA_UPDATE.md) et les règles d'architecture.
Relief, emprises, couverture OSM et détails absents restent visibles.</p>'''
    (ROOT / "index.html").write_text(page + "".join(cards) + "</main></html>", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", choices=[v["key"] for v in VIEWS])
    parser.add_argument("--offline", action="store_true")
    args = parser.parse_args()
    output = ROOT / "captures"
    output.mkdir(parents=True, exist_ok=True)
    atlas = (GAME / "assets/world/atlas.json").read_bytes()
    landmarks = (GAME / "assets/world/landmarks/landmarks.json").read_bytes()
    env = {k.upper(): v for k, v in os.environ.items()}
    env["PATH"] = "C:/msys64/ucrt64/bin;" + env.get("PATH", "")
    env["SAIDA_WINDOW_HIDDEN"] = "1"
    if args.offline:
        env["HTTP_PROXY"] = env["HTTPS_PROXY"] = "http://127.0.0.1:9"
    failures = 0
    for view in VIEWS:
        if args.only and args.only != view["key"]:
            continue
        env["SAIDA_WINDOW_SIZE"] = "x".join(map(str, view["size"]))
        instant, fov, cmd = capture_args(view, output)
        logpath = output / (view["key"] + ".log")
        try:
            with logpath.open("w", encoding="utf-8") as log:
                result = subprocess.run(cmd, cwd=GAME, env=env, stdout=log, stderr=log, timeout=600)
            code = result.returncode
        except subprocess.TimeoutExpired:
            code = -1
        logtext = logpath.read_text(encoding="utf-8", errors="replace")
        lines = logtext.splitlines()
        notes = [line for line in lines if "[World police] dispatch refused" in line]
        # A texture the asset budget refused is drawn as a placeholder: the
        # picture is incomplete, whatever else the log says.
        problems = [line for line in lines if line not in notes and ("[error]" in line or "FAIL" in line
                    or "asset memory budget exceeded" in line
                    or ("[World capture]" in line and ("pending" in line.lower() or "provisional" in line.lower())))]
        verified = code == 0 and not problems and (output / (view["key"] + ".png")).exists()
        data = dict(view, instant=instant, verticalFov=fov, command=cmd, returncode=code, offline=args.offline,
                    verified=verified, problems=problems, notes=notes, atlasSHA256=hashlib.sha256(atlas).hexdigest(),
                    landmarksSHA256=hashlib.sha256(landmarks).hexdigest(),
                    exeSHA256=hashlib.sha256(Path(cmd[0]).read_bytes()).hexdigest())
        (output / (view["key"] + ".json")).write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
        failures += not verified
        print(view["key"], "verified", verified, "exit", code, flush=True)
        report()
    report()
    return int(failures > 0)


if __name__ == "__main__":
    raise SystemExit(main())
