#!/usr/bin/env python3
"""Gera o NSP do atalho (forwarder) do MIL Hub e atualiza forwarder.json.

Executado fora do CI (requer hacbrewpack e prod.keys do console do mantenedor).
As chaves nunca entram no repositório.

Exemplo:
    python hub/tools/build-forwarder.py --hacbrewpack /caminho/hacbrewpack
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

HUB_DIR = Path(__file__).resolve().parent.parent
ASSETS_DIR = Path(__file__).resolve().parent / "forwarder_assets"
DEFAULT_ICON = HUB_DIR / "resources" / "img" / "icon.jpg"
DEFAULT_OUT_DIR = HUB_DIR / "resources" / "forwarder"

DEFAULT_TITLE_ID = "01004D494C481000"
DEFAULT_TITLE_NAME = "MIL Hub"
DEFAULT_AUTHOR = "MIL"
DEFAULT_NRO_PATH = "sdmc:/switch/mil_hub/mil_hub.nro"
DEFAULT_FORWARDER_VERSION = 2  # 2: ícone novo


def strip_jpeg_app_markers(jpeg: bytes) -> bytes:
    """Mantém apenas JFIF básico (FFE0) e dados da imagem, removendo EXIF/XMP (FFE1..FFEF)."""
    if len(jpeg) < 4 or jpeg[:2] != b"\xff\xd8":
        raise ValueError("Ícone não é um arquivo JPEG válido.")
    out = bytearray(b"\xff\xd8")
    i = 2
    while i < len(jpeg):
        if jpeg[i] != 0xFF:
            raise ValueError(f"Marcador JPEG inválido na posição {i}.")
        while i < len(jpeg) and jpeg[i] == 0xFF:
            i += 1
        if i >= len(jpeg):
            break
        marker = jpeg[i]
        i += 1
        if marker == 0xD9:  # EOI
            out.extend(b"\xff\xd9")
            break
        if marker == 0xDA:  # SOS: copia até o fim
            if i + 2 > len(jpeg):
                raise ValueError("Cabeçalho SOS truncado no JPEG.")
            out.extend(b"\xff\xda")
            out.extend(jpeg[i:])
            break
        if 0xD0 <= marker <= 0xD7 or marker == 0x01:
            out.extend(bytes([0xFF, marker]))
            continue
        if i + 2 > len(jpeg):
            raise ValueError("Segmento JPEG truncado.")
        seg_len = (jpeg[i] << 8) | jpeg[i + 1]
        if seg_len < 2 or i + seg_len > len(jpeg):
            raise ValueError("Tamanho de segmento JPEG inválido.")
        if marker == 0xC0:
            height = (jpeg[i + 3] << 8) | jpeg[i + 4]
            width = (jpeg[i + 5] << 8) | jpeg[i + 6]
            if (width, height) != (256, 256):
                raise ValueError(f"Ícone do Switch precisa ser 256x256 (recebido {width}x{height}).")
        elif marker in (0xC1, 0xC2):
            raise ValueError("Ícone do Switch precisa ser JPEG baseline (SOF0), não progressivo.")
        # Remove APP1..APP15 (EXIF/XMP/ICC), que podem deixar o ícone em branco no menu do Switch.
        if not (0xE1 <= marker <= 0xEF):
            out.extend(bytes([0xFF, marker]))
            out.extend(jpeg[i : i + seg_len])
        i += seg_len
    return bytes(out)


def build_nacp(title_id: int, name: str, author: str, display_version: str) -> bytes:
    """Monta um control.nacp limpo de 16 KB (sem alocação desnecessária de save na NAND)."""
    nacp = bytearray(0x4000)
    name_bytes = name.encode("utf-8")[:0x1FF]
    author_bytes = author.encode("utf-8")[:0xFF]
    for slot in range(16):
        base = slot * 0x300
        nacp[base : base + len(name_bytes)] = name_bytes
        nacp[base + 0x200 : base + 0x200 + len(author_bytes)] = author_bytes

    nacp[0x3025] = 0x00  # startup_user_account: abre direto sem pedir perfil
    nacp[0x3026] = 0x00  # user_account_switch_lock
    nacp[0x3027] = 0x01  # add_on_content_registration_type: on demand
    struct.pack_into("<I", nacp, 0x302C, 0x0000FFFF)  # todos os 16 idiomas preenchidos
    nacp[0x3034] = 0x00  # screenshot permitido
    nacp[0x3035] = 0x02  # video_capture automático
    struct.pack_into("<Q", nacp, 0x3038, title_id)  # presence_group_id

    ver_bytes = display_version.encode("utf-8")[:0x0F]
    nacp[0x3060 : 0x3060 + len(ver_bytes)] = ver_bytes
    struct.pack_into("<Q", nacp, 0x3070, title_id + 0x1000)  # add_on_content_base_id
    struct.pack_into("<Q", nacp, 0x3078, title_id)  # save_data_owner_id
    # 0x3080..0x3097 (save sizes) permanecem 0 para não reservar espaço inútil na NAND.
    nacp[0x30F0] = 0x02  # logo_type: Nintendo
    nacp[0x30F1] = 0x00  # logo_handling: auto
    for idx in range(8):
        struct.pack_into("<Q", nacp, 0x30B0 + idx * 8, title_id)  # local_communication_id
    struct.pack_into("<Q", nacp, 0x3100, title_id)  # seed_for_pseudo_device_id
    return bytes(nacp)


def patch_npdm(npdm_template: bytes, title_id: int, short_name: str) -> bytes:
    """Atualiza nome e program_id (ACI0/ACID) no template main.npdm."""
    npdm = bytearray(npdm_template)
    if npdm[:4] != b"META":
        raise ValueError("Template main.npdm inválido (sem cabeçalho META).")
    title_field = short_name.encode("utf-8")[:0x0F]
    npdm[0x20:0x30] = title_field.ljust(0x10, b"\x00")
    aci0_off, _, acid_off, _ = struct.unpack_from("<IIII", npdm, 0x70)
    if npdm[aci0_off : aci0_off + 4] != b"ACI0" or npdm[acid_off + 0x200 : acid_off + 0x204] != b"ACID":
        raise ValueError("Template main.npdm inválido (ACI0/ACID ausentes).")
    struct.pack_into("<Q", npdm, aci0_off + 0x10, title_id)
    struct.pack_into("<QQ", npdm, acid_off + 0x210, title_id, title_id)
    return bytes(npdm)


def verify_pfs0_nsp(nsp_bytes: bytes) -> list[str]:
    if len(nsp_bytes) < 16:
        raise ValueError("NSP gerado está vazio ou truncado.")
    magic, count, str_size, _ = struct.unpack_from("<4sIII", nsp_bytes, 0)
    if magic != b"PFS0" or count < 3:
        raise ValueError(f"Cabeçalho PFS0 inesperado no NSP: magic={magic!r}, count={count}")
    str_off = 16 + count * 24
    data_off = str_off + str_size
    names: list[str] = []
    for idx in range(count):
        off, size, name_off, _ = struct.unpack_from("<QQII", nsp_bytes, 16 + idx * 24)
        end = nsp_bytes.index(b"\x00", str_off + name_off)
        name = nsp_bytes[str_off + name_off : end].decode("ascii")
        if data_off + off + size > len(nsp_bytes):
            raise ValueError(f"Entrada PFS0 fora dos limites do arquivo: {name}")
        names.append(name)
    if not any(n.endswith(".cnmt.nca") for n in names):
        raise ValueError("NSP gerado não contém .cnmt.nca.")
    return names


def find_default_keys() -> Path | None:
    env = os.environ.get("PROD_KEYS")
    if env and Path(env).is_file():
        return Path(env)
    home_keys = Path.home() / ".switch" / "prod.keys"
    if home_keys.is_file():
        return home_keys
    return None


def find_default_hacbrewpack() -> str:
    env = os.environ.get("HACBREWPACK")
    if env and Path(env).is_file():
        return env
    found = shutil.which("hacbrewpack")
    if found:
        return found
    return "hacbrewpack"


def main() -> int:
    parser = argparse.ArgumentParser(description="Gera mil_hub_forwarder.nsp e forwarder.json")
    parser.add_argument("--keys", type=Path, default=find_default_keys(), help="Caminho para prod.keys")
    parser.add_argument("--hacbrewpack", default=find_default_hacbrewpack(), help="Executável do hacbrewpack")
    parser.add_argument("--title-id", default=DEFAULT_TITLE_ID, help="Title ID hex de 16 dígitos")
    parser.add_argument("--title-name", default=DEFAULT_TITLE_NAME, help="Nome exibido no menu do Switch")
    parser.add_argument("--author", default=DEFAULT_AUTHOR, help="Autor no NACP")
    parser.add_argument("--nro-path", default=DEFAULT_NRO_PATH, help="Caminho do .nro no cartão SD")
    parser.add_argument("--forwarder-version", type=int, default=DEFAULT_FORWARDER_VERSION, help="Versão inteira do forwarder")
    parser.add_argument("--icon", type=Path, default=DEFAULT_ICON, help="Ícone JPEG 256x256")
    parser.add_argument("--out-dir", type=Path, default=DEFAULT_OUT_DIR, help="Pasta de saída (resources/forwarder)")
    args = parser.parse_args()

    if not args.keys or not args.keys.is_file():
        print("Erro: prod.keys não encontrado. Passe --keys /caminho/prod.keys ou defina ~/.switch/prod.keys.", file=sys.stderr)
        return 1

    title_id_hex = args.title_id.strip().upper()
    if len(title_id_hex) != 16:
        print(f"Erro: Title ID inválido: {title_id_hex}", file=sys.stderr)
        return 1
    title_id_int = int(title_id_hex, 16)
    if title_id_hex == "01004D494C480000":
        print("Erro: Title ID do forwarder não pode ser igual ao do mil_hub.nro (01004D494C480000).", file=sys.stderr)
        return 1

    for required in ("main", "main.npdm", "NintendoLogo.png", "StartupMovie.gif"):
        if not (ASSETS_DIR / required).is_file():
            print(f"Erro: asset obrigatório ausente em {ASSETS_DIR / required}", file=sys.stderr)
            return 1

    clean_icon = strip_jpeg_app_markers(args.icon.read_bytes())
    nacp_bytes = build_nacp(title_id_int, args.title_name, args.author, str(args.forwarder_version))
    npdm_bytes = patch_npdm((ASSETS_DIR / "main.npdm").read_bytes(), title_id_int, "MILHub")

    with tempfile.TemporaryDirectory(prefix="mil_hub_fwd_") as tmp:
        work = Path(tmp)
        for sub in ("exefs", "control", "romfs", "logo"):
            (work / sub).mkdir()

        shutil.copy2(ASSETS_DIR / "main", work / "exefs" / "main")
        (work / "exefs" / "main.npdm").write_bytes(npdm_bytes)
        (work / "control" / "control.nacp").write_bytes(nacp_bytes)
        (work / "control" / "icon_AmericanEnglish.dat").write_bytes(clean_icon)
        shutil.copy2(ASSETS_DIR / "NintendoLogo.png", work / "logo" / "NintendoLogo.png")
        shutil.copy2(ASSETS_DIR / "StartupMovie.gif", work / "logo" / "StartupMovie.gif")

        nro_bytes = args.nro_path.encode("utf-8")
        (work / "romfs" / "nextNroPath").write_bytes(nro_bytes)
        (work / "romfs" / "nextArgv").write_bytes(nro_bytes)

        cmd = [
            str(args.hacbrewpack),
            "-k",
            str(args.keys),
            "--titleid",
            title_id_hex.lower(),
            "--titlename",
            args.title_name,
            "--titlepublisher",
            args.author,
            "--nopatchnacplogo",
        ]
        proc = subprocess.run(cmd, cwd=work, capture_output=True, text=True)
        if proc.returncode != 0:
            print(proc.stdout, file=sys.stderr)
            print(proc.stderr, file=sys.stderr)
            return proc.returncode

        built_nsp = work / "hacbrewpack_nsp" / f"{title_id_hex.lower()}.nsp"
        if not built_nsp.is_file():
            print("Erro: hacbrewpack terminou sem gerar o arquivo .nsp esperado.", file=sys.stderr)
            return 1

        nsp_bytes = built_nsp.read_bytes()
        nca_names = verify_pfs0_nsp(nsp_bytes)

        args.out_dir.mkdir(parents=True, exist_ok=True)
        out_nsp = args.out_dir / "mil_hub_forwarder.nsp"
        out_json = args.out_dir / "forwarder.json"

        out_nsp.write_bytes(nsp_bytes)
        sha256_hex = hashlib.sha256(nsp_bytes).hexdigest()
        manifest = {
            "forwarderVersion": args.forwarder_version,
            "titleId": title_id_hex,
            "nroPath": args.nro_path,
            "sha256": sha256_hex,
            "size": len(nsp_bytes),
        }
        out_json.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    print(f"NSP gerado em: {out_nsp}")
    print(f"  NCAs: {', '.join(nca_names)}")
    print(f"  Tamanho: {len(nsp_bytes)} bytes")
    print(f"  SHA-256: {sha256_hex}")
    print(f"Manifesto atualizado em: {out_json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
