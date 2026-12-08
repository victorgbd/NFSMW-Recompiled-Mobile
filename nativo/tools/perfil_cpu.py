#!/usr/bin/env python3
"""Puts function names on a CPU profile from nfsmw_perfil_pc (logs/perfil_pc_N.csv).

The profile is taken with F6 (View + Y on the Xbox controller): for nfsmw_perfil_pc_duracion_s it suspends the busy
threads every ~1 ms and records the program counter and a few stack words that point into a known module. Names
come from the linker maps that the Windows/UWP build leaves next to the binaries (nfsmw.map, rexruntime.map). They
must be from the same build as the profile: each map's timestamp is checked against the one in the CSV.

    python tools/perfil_cpu.py perfil_pc_1.csv                 maps of the UWP build (out/uwp, sdk/out/uwp-amd64)
    python tools/perfil_cpu.py perfil_pc_1.csv --build win     maps of the PC build
    python tools/perfil_cpu.py perfil_pc_1.csv --hilo Main     only threads whose name contains "Main"

Per thread it lists:
  - "propio": where the thread was (program counter). The function that actually burns the time.
  - "en la pila": functions with an address in the sampled stack, counted once per sample. Rough inclusive
    time: a stack word may be a stale return address, so read it as a hint of who calls the hot functions.
"""

import argparse
import bisect
import collections
import os
import re
import sys

RAIZ = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
LINEA_MAPA = re.compile(r"^\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{16})\s")


class Mapa:
    def __init__(self, ruta):
        self.ruta = ruta
        self.base = 0x140000000
        self.marca = None
        simbolos = {}
        with open(ruta, encoding="utf-8", errors="replace") as f:
            for linea in f:
                if linea.startswith(" Timestamp is "):
                    self.marca = linea.split()[2].lower()
                elif linea.startswith(" Preferred load address is "):
                    self.base = int(linea.split()[-1], 16)
                else:
                    m = LINEA_MAPA.match(linea)
                    if m and not m.group(1).startswith("__imp_"):
                        simbolos.setdefault(int(m.group(2), 16) - self.base, m.group(1))
        self.rvas = sorted(simbolos)
        self.nombres = [simbolos[r] for r in self.rvas]

    def nombre(self, rva):
        i = bisect.bisect_right(self.rvas, rva) - 1
        if i < 0:
            return None
        return self.nombres[i]


def buscar_mapas(build):
    carpetas = {
        "uwp": [os.path.join(RAIZ, "out", "uwp"), os.path.join(RAIZ, "sdk", "out", "uwp-amd64")],
        "win": [os.path.join(RAIZ, "out", "win"), os.path.join(RAIZ, "sdk", "out", "win-amd64")],
    }[build]
    mapas = {}
    for modulo, fichero in (("nfsmw.exe", "nfsmw.map"), ("rexruntime.dll", "rexruntime.map")):
        for carpeta in carpetas:
            ruta = os.path.join(carpeta, fichero)
            if os.path.exists(ruta):
                mapas[modulo] = Mapa(ruta)
                break
    return mapas


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("csv")
    parser.add_argument("--build", choices=["uwp", "win"], default="uwp")
    parser.add_argument("--hilo", default="", help="only threads whose name contains this text")
    parser.add_argument("--top", type=int, default=25)
    args = parser.parse_args()

    modulos = {}  # index -> (name, timestamp)
    hilos = {}  # index -> (id, name, cpu_max)
    muestras = []
    with open(args.csv, encoding="utf-8", errors="replace") as f:
        for linea in f:
            linea = linea.rstrip("\r\n")
            if not linea:
                continue
            campos = linea.split(";")
            if campos[0] == "#modulo":
                modulos[campos[1]] = (campos[2].lower(), campos[5].lower() if len(campos) > 5 else None)
            elif campos[0] == "#hilo":
                hilos[int(campos[1])] = (campos[2], campos[3], float(campos[5]))
            elif campos[0].startswith("#"):
                continue
            else:
                direcciones = [(campos[i], int(campos[i + 1], 16)) for i in range(1, len(campos) - 1, 2)]
                muestras.append((int(campos[0]), direcciones))

    mapas = buscar_mapas(args.build)
    for indice, (nombre, marca) in modulos.items():
        mapa = mapas.get(nombre)
        if mapa and marca and mapa.marca and mapa.marca != marca:
            print(f"AVISO: {mapa.ruta} es de otra compilacion ({mapa.marca}, el perfil {marca}): nombres falsos",
                  file=sys.stderr)
    if not mapas:
        print("AVISO: no hay mapas (.map) de esa compilacion: solo modulo+desplazamiento", file=sys.stderr)

    def simbolo(modulo, desplazamiento):
        if modulo == "-":
            return f"?{desplazamiento:X}"
        nombre_modulo = modulos.get(modulo, ("?", None))[0]
        mapa = mapas.get(nombre_modulo)
        nombre = mapa.nombre(desplazamiento) if mapa else None
        return nombre if nombre else f"{nombre_modulo}+{desplazamiento:X}"

    por_hilo = collections.defaultdict(list)
    for hilo, direcciones in muestras:
        por_hilo[hilo].append(direcciones)

    total = len(muestras)
    print(f"{total} muestras, {len(por_hilo)} hilos ocupados")
    for hilo, lista in sorted(por_hilo.items(), key=lambda x: -len(x[1])):
        ident, nombre, cpu_max = hilos.get(hilo, ("?", "?", 0.0))
        if args.hilo and args.hilo.lower() not in nombre.lower():
            continue
        n = len(lista)
        propio = collections.Counter()
        pila = collections.Counter()
        modulos_propio = collections.Counter()
        for direcciones in lista:
            if not direcciones:
                continue
            m, d = direcciones[0]
            propio[simbolo(m, d)] += 1
            modulos_propio[modulos.get(m, ("?",))[0] if m != "-" else "(fuera de modulos conocidos)"] += 1
            pila.update({simbolo(mm, dd) for mm, dd in direcciones})
        print()
        print(f"=== {nombre} (id {ident}): {n} muestras, CPU maxima {cpu_max * 100:.0f} % de un nucleo")
        print("  modulos: " + ", ".join(f"{k} {v * 100 / n:.0f} %" for k, v in modulos_propio.most_common(6)))
        print("  propio:")
        for s, c in propio.most_common(args.top):
            print(f"    {c * 100 / n:5.1f} %  {s}")
        print("  en la pila (aproximado):")
        for s, c in pila.most_common(args.top):
            print(f"    {c * 100 / n:5.1f} %  {s}")


if __name__ == "__main__":
    main()
