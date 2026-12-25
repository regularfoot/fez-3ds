#!/usr/bin/env python3
"""Pair over SD once. Fetch reports and optionally replace FEZ Physics over LAN."""
import argparse
import hashlib
import hmac
import ipaddress
import os
from pathlib import Path
import socket
import struct
import tempfile

ROOT = Path(__file__).resolve().parent
KEY = Path.home() / "Library/Application Support/fez-physics/pair.bin"
LOGS = ("fez-physics.log", "fez-render.log", "fez-trials.log", "fez-trace.csv",
        "fez-stall.log", "fez-error.txt", "fez-audio.txt")


def store_reports(folder, name, data):
    # Older receivers already transfer the render log. Keep the latest
    # run at the root and unpack the other launcher into a fixed subfolder.
    if name == "fez-render.log" and b"\nFEZ-OTHER " in data:
        primary, archive = data.split(b"\nFEZ-OTHER ", 1)
        mode, _, archive = archive.partition(b"\n")
        physics, _, archive = archive.partition(b"\nFEZ-RENDER\n")
        render, _, archive = archive.partition(b"\nFEZ-TRIALS\n")
        trials, end, extra = archive.partition(b"\nFEZ-END\n")
        if mode in (b"3dsx", b"cia") and physics and render and trials and end and not extra:
            previous = folder / mode.decode("ascii")
            previous.mkdir()
            for path, body in zip(LOGS[:3], (physics, render, trials)):
                (previous / path).write_bytes(body)
            print("Предыдущий прогон", previous)
            data = primary
        else:
            print("Неполный второй отчёт, сохраняю исходный журнал")
    (folder / name).write_bytes(data)


def pair(sd):
    folder = sd / "3ds/fez-sync"
    if not (folder / "fez-sync.3dsx").is_file():
        raise ValueError("На карте нет FEZ Sync")
    KEY.parent.mkdir(parents=True, mode=0o700, exist_ok=True)
    if not KEY.exists():
        with open(os.open(KEY, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600), "wb") as file:
            file.write(os.urandom(32))
    key = KEY.read_bytes()
    if len(key) != 32:
        raise ValueError("Повреждён ключ Mac")
    device = folder / "pair.bin"
    if device.exists():
        if device.read_bytes() != key:
            raise ValueError("Карта уже связана с другим ключом")
    else:
        with device.open("xb") as file:
            file.write(key)
    print("Карта связана с этим Mac")


def sync(sock, key, binary, output):
    def read(count):
        data = bytearray()
        while len(data) < count:
            chunk = sock.recv(count - len(data))
            if not chunk:
                raise ConnectionError("Консоль закрыла соединение")
            data.extend(chunk)
        return bytes(data)

    def tag(role, value):
        return hmac.digest(key, role + nonces + value, "sha256")

    def verify(role, value):
        if not hmac.compare_digest(tag(role, value), read(32)):
            raise ValueError("Не совпадает подпись устройства или данных")

    package = (binary.startswith(b"  \0\0") and binary[0x3a00:0x3a04] == b"NCCH" and
               binary[0x3a18:0x3a20] == struct.pack("<Q", 0x000400000F3E4300))
    if len(key) != 32 or (binary and (not (package or binary.startswith(b"3DSX")) or
                                      not 32 <= len(binary) <= 8 * 1024 * 1024)):
        raise ValueError("Проверь ключ и файл FEZ Physics")
    digest = hashlib.sha256(binary).digest() if binary else bytes(32)
    nonces = read(32) + os.urandom(32)
    sock.sendall(nonces[32:] + digest + tag(b"M", digest))
    verify(b"D", digest)
    output.mkdir(parents=True, exist_ok=True)
    folder = Path(tempfile.mkdtemp(prefix="old-", dir=output))
    for index, name in enumerate(LOGS):
        size, = struct.unpack(">I", read(4))
        if size > 1024 * 1024:
            raise ValueError("Слишком большой отчёт")
        data = read(size)
        verify(bytes([index]), hashlib.sha256(data).digest())
        if data:
            store_reports(folder, name, data)
    print("Папка с отчётами", folder)
    sock.sendall(struct.pack(">I", len(binary)) + binary)
    verify(b"K", digest)
    if binary:
        print("Сборка на SD проверена по SHA-256", digest.hex())
        if package:
            print("Установи /cias/FEZ-Physics.cia через FBI.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("ip", nargs="?")
    parser.add_argument("--pair", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--logs", action="store_true")
    mode.add_argument("--cia", action="store_true")
    mode.add_argument("--atlas", action="store_true", help="Заменить тест Physics в Homebrew Launcher полным прогоном Atlas")
    args = parser.parse_args()
    if args.pair:
        pair(args.pair)
        return
    address = args.ip or input("Введи IP с экрана FEZ Sync на 3DS и нажми Enter  ").strip()
    ip = ipaddress.IPv4Address(address)
    if not ip.is_private or ip.is_unspecified or ip.is_multicast:
        raise ValueError("Нужен локальный IPv4 консоли")
    key = KEY.read_bytes()
    path = ROOT / ("cias/FEZ-Physics.cia" if args.cia else "3ds/fez-physics/fez-physics.3dsx")
    if args.atlas:
        path = ROOT / "fez-atlas.3dsx"
        print("Atlas займёт место Physics в Homebrew Launcher. Обычная синхронизация вернёт Physics.")
    binary = b"" if args.logs else path.read_bytes()
    if not args.logs and not binary:
        raise ValueError("Пустой файл сборки")
    with socket.create_connection((str(ip), 37463), timeout=10) as sock:
        sock.settimeout(45)
        sync(sock, key, binary, ROOT / "reports")
    print("Готово. Нажми START на консоли.")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError) as exc:
        raise SystemExit(f"Синхронизация не завершена. {exc}")
