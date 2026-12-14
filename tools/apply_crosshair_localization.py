#!/usr/bin/env python3
"""Insert fine-crosshair labels into NextClient UTF-16 localization files.

The labels live here as UTF-8 text so the fork can be pushed through tools that
cannot upload UTF-16 assets. Running the script again is a no-op.
"""

from pathlib import Path
import sys

KEYS = [
    "GameUI_CrosshairLength",
    "GameUI_CrosshairThickness",
    "GameUI_CrosshairGap",
    "GameUI_CrosshairOutline",
    "GameUI_CrosshairCenterDot",
    "GameUI_CrosshairAlpha",
    "GameUI_CrosshairRecoil",
    "GameUI_CrosshairSniper",
]

TRANSLATIONS = {
    "brazilian": ["Comprimento", "Espessura", "Espaço", "Contorno", "Ponto central", "Opacidade (0 = auto)", "Expandir ao atirar", "Mostrar em snipers sem mira"],
    "english": ["Length", "Thickness", "Gap", "Outline", "Center dot", "Opacity (0 = auto)", "Expand when firing", "Show for unscoped snipers"],
    "italian": ["Lunghezza", "Spessore", "Spazio", "Contorno", "Punto centrale", "Opacità (0 = auto)", "Espandi sparando", "Mostra per fucili senza ottica"],
    "portuguese": ["Comprimento", "Espessura", "Espaço", "Contorno", "Ponto central", "Opacidade (0 = auto)", "Expandir ao disparar", "Mostrar em snipers sem mira"],
    "russian": ["Длина", "Толщина", "Зазор", "Обводка", "Центральная точка", "Непрозрачность (0 = авто)", "Расширять при стрельбе", "Показывать без оптики"],
    "schinese": ["长度", "粗细", "间隙", "描边", "中心点", "不透明度（0=自动）", "开枪时扩散", "狙击枪不开镜时显示"],
    "spanish": ["Longitud", "Grosor", "Espacio", "Contorno", "Punto central", "Opacidad (0 = auto)", "Expandir al disparar", "Mostrar en francotiradores sin mira"],
    "turkish": ["Uzunluk", "Kalınlık", "Boşluk", "Kontur", "Merkez nokta", "Opaklık (0 = otomatik)", "Ateş ederken genişlet", "Dürbünsüz keskin nişancılarda göster"],
    "ukrainian": ["Довжина", "Товщина", "Зазор", "Обведення", "Центральна точка", "Непрозорість (0 = авто)", "Розширювати під час стрільби", "Показувати без оптики"],
}


def patch(path: Path, values: list[str]) -> None:
    raw = path.read_bytes()
    double_bom = raw.startswith(b"\xff\xfe\xff\xfe")
    text = raw.decode("utf-16")
    prefix = ""
    if double_bom and text.startswith("\ufeff"):
        prefix = "\ufeff"
        text = text[1:]

    if "GameUI_CrosshairLength" in text:
        return

    newline = "\r\n" if "\r\n" in text else "\n"
    lines = text.splitlines(True)
    index = next(i for i, line in enumerate(lines) if "GameUI_CrosshairDynamic" in line)
    indent = lines[index][: len(lines[index]) - len(lines[index].lstrip("\t "))]
    lines[index + 1 : index + 1] = [
        f'{indent}"{key}"\t"{value}"{newline}' for key, value in zip(KEYS, values)
    ]

    out = (prefix + "".join(lines)).encode("utf-16")
    if double_bom and not out.startswith(b"\xff\xfe\xff\xfe"):
        out = b"\xff\xfe" + out
    path.write_bytes(out)


def main() -> int:
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent
    resource_dir = root / "assets" / "cstrike" / "resource"
    for language, values in TRANSLATIONS.items():
        patch(resource_dir / f"nextclient_{language}.txt", values)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
