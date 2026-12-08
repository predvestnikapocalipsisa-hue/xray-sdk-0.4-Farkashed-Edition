"""Discover OGSR x64 loader candidates without symbols or executing the image.

Produces analysis profiles, never an authorization to install a hook. Python 3.10+;
requires pefile and capstone. See --help for scan and verification commands.
"""
from __future__ import annotations

import argparse
import bisect
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

import capstone as cs
from capstone import x86_const as x86
import pefile

SCHEMA = 1
RULES = {
    "level_load": ("IGame_Level::Load", "Incompatible level version."),
    "collision_load": ("CObjectSpace::Load", "CFORM_CURRENT_VERSION == H.version"),
    "renderer_load": ("~ LevelResources load...", "level.geom"),
    "spawn_parse": ("Saved game doesn't correspond to the spawn : DELETE SAVED GAME!",
                    "Spawn version mismatch - REBUILD SPAWN!",
                    "* %d spawn points are successfully loaded"),
    "spawn_by_name": ('FS.exist(file_name, "$game_spawn$", *m_spawn_name, ".spawn")',
                      "* Loading spawn registry..."),
    "spawn_from_save": ("Cannot find chunk SPAWN_CHUNK_DATA!", "FS.exist(game_name)"),
}
ANCHORS = {s for values in RULES.values() for s in values} | {
    "CALifeSpawnRegistry::load", "CALifeUpdateManager::load", "CGamePersistent::OnEvent",
    "level", "level.cform", "level.geom", "level.geomX", "level.geomx", "$level$",
}


def hx(value):
    return hex(value)


class Image:
    def __init__(self, path):
        self.path = Path(path).resolve()
        self.data = self.path.read_bytes()
        self.pe = pefile.PE(data=self.data, fast_load=True)
        if self.pe.FILE_HEADER.Machine != 0x8664 or self.pe.OPTIONAL_HEADER.Magic != 0x20B:
            raise ValueError("Only PE32+ AMD64 is supported; x86 needs separate discovery rules")
        self.pe.parse_data_directories(directories=[3])
        if not hasattr(self.pe, "DIRECTORY_ENTRY_EXCEPTION"):
            raise ValueError("No x64 exception directory; cannot establish function boundaries")
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.sections = [(s.VirtualAddress, s.get_data()) for s in self.pe.sections
                         if s.Characteristics & 0x20000000]
        self.entries = {e.struct.BeginAddress: (e.struct.BeginAddress, e.struct.EndAddress,
                                               e.struct.UnwindData)
                        for e in self.pe.DIRECTORY_ENTRY_EXCEPTION}
        self.starts = sorted(self.entries)
        self.roots = {}
        self.fragments = {}
        for entry in self.entries.values():
            root = self.primary(entry)
            self.fragments.setdefault(root, []).append(entry)
        self.md = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_64)
        self.md.detail = True
        self.decoded = {}
        self.strings = {}
        # Search initialized, non-executable sections, not PDB/debug paths.
        for section in self.pe.sections:
            if section.Characteristics & 0x20000000:
                continue
            for match in re.finditer(rb"[\x20-\x7e]{5,}\x00", section.get_data()):
                value = match[0][:-1].decode("ascii")
                if value in ANCHORS:
                    self.strings[section.VirtualAddress + match.start()] = value
        self.references = self.find_references()

    def executable(self, rva):
        return any(start <= rva < start + len(data) for start, data in self.sections)

    def owner(self, rva):
        i = bisect.bisect_right(self.starts, rva) - 1
        if i >= 0:
            entry = self.entries[self.starts[i]]
            if rva < entry[1]:
                return entry
        return None

    def primary(self, entry):
        seen = set()
        while True:
            start, end, unwind = entry
            if start in self.roots:
                root = self.roots[start]
                break
            if start in seen:
                raise ValueError("Cyclic unwind chain")
            seen.add(start)
            if end <= start or not self.executable(start) or not self.executable(end - 1):
                raise ValueError("Unwind entry outside executable sections")
            header = self.pe.get_data(unwind, 4)
            if len(header) != 4:
                raise ValueError("Truncated unwind header")
            if not (header[0] >> 3) & 4:
                root = start
                break
            at = unwind + 4 + ((header[2] + 1) // 2) * 4
            chain = self.pe.get_data(at, 12)
            if len(chain) != 12:
                raise ValueError("Truncated unwind chain")
            entry = struct.unpack("<III", chain)
        for start in seen:
            self.roots[start] = root
        return root

    def decode(self, entry):
        if entry[0] not in self.decoded:
            raw = self.pe.get_data(entry[0], entry[1] - entry[0])
            self.decoded[entry[0]] = list(self.md.disasm(raw, entry[0]))
        return self.decoded[entry[0]]

    def find_references(self):
        refs = []
        pattern = re.compile(rb"[\x48-\x4f][\x8b\x8d][\x05\x0d\x15\x1d\x25\x2d\x35\x3d]")
        for start, code in self.sections:
            for match in pattern.finditer(code):
                off = match.start()
                if off + 7 > len(code):
                    continue
                rva = start + off
                target = rva + 7 + struct.unpack_from("<i", code, off + 3)[0]
                if target not in self.strings:
                    continue
                entry = self.owner(rva)
                if entry is None:
                    continue
                # Decode from a real unwind boundary, rejecting matching bytes
                # that happen to occur inside another instruction.
                ins = next((i for i in self.decode(entry) if i.address == rva), None)
                if ins is None or ins.size != 7 or ins.mnemonic != "lea":
                    continue
                refs.append({"string": self.strings[target], "string_rva": hx(target),
                             "instruction_rva": hx(rva), "fragment_rva": hx(entry[0]),
                             "root_rva": hx(self.primary(entry))})
        return sorted(refs, key=lambda r: int(r["instruction_rva"], 16))

    def instructions(self, root):
        return [i for entry in sorted(self.fragments[root]) for i in self.decode(entry)]

    def signature(self, root, limit=64):
        entry = self.entries.get(root)
        if entry is None:
            raise ValueError("Primary function not present in exception table")
        raw, mask = bytearray(), bytearray()
        for ins in self.decode(entry):
            if len(raw) + ins.size > limit:
                break
            part = bytearray(b"\xff" * ins.size)
            # RIP displacements, direct branches and address-like immediates
            # are unstable across layout changes. This is a fingerprint for
            # revalidation; a match does not establish ABI compatibility.
            if any(o.type == cs.CS_OP_MEM and o.mem.base == x86.X86_REG_RIP for o in ins.operands):
                part[ins.disp_offset:ins.disp_offset + ins.disp_size] = b"\0" * ins.disp_size
            if ins.group(cs.CS_GRP_JUMP) or ins.group(cs.CS_GRP_CALL):
                if ins.imm_size:
                    part[ins.imm_offset:ins.imm_offset + ins.imm_size] = b"\0" * ins.imm_size
            elif any(o.type == cs.CS_OP_IMM and self.base <= o.imm < self.base + self.pe.OPTIONAL_HEADER.SizeOfImage
                     for o in ins.operands):
                part[ins.imm_offset:ins.imm_offset + ins.imm_size] = b"\0" * ins.imm_size
            raw.extend(ins.bytes)
            mask.extend(part)
        if len(raw) < 16:
            return None
        pattern = b"".join(re.escape(bytes([b])) if m else b"." for b, m in zip(raw, mask))
        matches = [start + m.start() for start, data in self.sections
                   for m in re.finditer(b"(?=(" + pattern + b"))", data, re.DOTALL)]
        return {"bytes": raw.hex(), "mask": mask.hex(),
                "executable_matches": list(map(hx, matches)),
                "unique_at_entry": matches == [root]}

    def candidate(self, root, evidence):
        fragments = sorted(self.fragments[root])
        return {"rva": hx(root), "status": "static_candidate",
                "runtime_validated": False, "abi_verified": False,
                "fragments": [{"begin": hx(a), "end": hx(b)} for a, b, _ in fragments],
                "code_sha256": hashlib.sha256(b"".join(self.pe.get_data(a, b-a)
                                                       for a, b, _ in fragments)).hexdigest(),
                "entry_signature": self.signature(root), "evidence": evidence}


def role_candidates(image):
    by_root = {}
    for ref in image.references:
        by_root.setdefault(int(ref["root_rva"], 16), []).append(ref)
    result = {}
    for role, anchors in RULES.items():
        candidates = []
        for root, refs in by_root.items():
            observed = {r["string"] for r in refs}
            if set(anchors) <= observed:
                item = image.candidate(root, [r for r in refs if r["string"] in anchors])
                # A source function may be inlined into a larger caller. Do
                # not expose that caller as a ready-to-hook named overload.
                warnings = []
                if role == "collision_load" and "IGame_Level::Load" in observed:
                    warnings.append("Collision loader is contained in the level loader; no separate entry established")
                if role.startswith("spawn_") and role != "spawn_parse":
                    if "CALifeUpdateManager::load" in observed or "CGamePersistent::OnEvent" in observed:
                        warnings.append("Spawn overload is contained in a larger caller; no separate entry established")
                item["warnings"] = warnings
                candidates.append(item)
        result[role] = {"status": "missing" if not candidates else
                        "single_candidate" if len(candidates) == 1 else "ambiguous",
                        "candidates": candidates}
    return result


def discover_readers(image, roles):
    """Track literal RDX/R8 arguments to direct x64 calls at known loaders.

    Deliberately limited: indirect calls, inlined readers and transformed
    arguments are reported as missing instead of guessed.
    """
    found = {"fs_r_open": {}, "fs_rs_open": {}}
    for role, filenames, output in [
        ("level_load", {"level"}, "fs_r_open"),
        ("collision_load", {"level.cform"}, "fs_r_open"),
        ("renderer_load", {"level.geom", "level.geomX", "level.geomx"}, "fs_rs_open"),
    ]:
        for candidate in roles[role]["candidates"]:
            root = int(candidate["rva"], 16)
            for fragment in image.fragments[root]:
                arguments = {}
                for ins in image.decode(fragment):
                    if ins.mnemonic == "call":
                        if arguments.get(x86.X86_REG_RDX) == "$level$" and arguments.get(x86.X86_REG_R8) in filenames:
                            if ins.operands[0].type == cs.CS_OP_IMM:
                                target = ins.operands[0].imm
                                entry = image.owner(target)
                                if entry and entry[0] == target and image.primary(entry) == target:
                                    found[output].setdefault(target, []).append({
                                        "caller_role": role, "caller_rva": hx(root),
                                        "call_rva": hx(ins.address), "path": "$level$",
                                        "filename": arguments[x86.X86_REG_R8]})
                        arguments.clear()
                        continue
                    if ins.group(cs.CS_GRP_JUMP) or ins.group(cs.CS_GRP_RET):
                        arguments.clear()
                        continue
                    _, writes = ins.regs_access()
                    for register in writes:
                        if register in (x86.X86_REG_RDX, x86.X86_REG_EDX, x86.X86_REG_DX, x86.X86_REG_DL, x86.X86_REG_DH):
                            arguments.pop(x86.X86_REG_RDX, None)
                        if register in (x86.X86_REG_R8, x86.X86_REG_R8D, x86.X86_REG_R8W, x86.X86_REG_R8B):
                            arguments.pop(x86.X86_REG_R8, None)
                    if ins.mnemonic == "lea" and ins.operands[0].type == cs.CS_OP_REG:
                        source = ins.operands[1]
                        if source.type == cs.CS_OP_MEM and source.mem.base == x86.X86_REG_RIP:
                            value = image.strings.get(ins.address + ins.size + source.mem.disp)
                            if value:
                                arguments[ins.operands[0].reg] = value
    return {role: {"status": "missing" if not targets else "single_candidate" if len(targets) == 1 else "ambiguous",
                   "candidates": [image.candidate(root, refs) for root, refs in targets.items()]}
            for role, targets in found.items()}


def scan(path):
    image = Image(path)
    roles = role_candidates(image)
    roles.update(discover_readers(image, roles))
    return {"schema_version": SCHEMA, "purpose": "offline_discovery_only",
            "hook_installation_allowed": False,
            "image": {"path": str(image.path), "sha256": hashlib.sha256(image.data).hexdigest(),
                      "machine": "AMD64", "preferred_base": hx(image.base),
                      "dynamic_base": bool(image.pe.OPTIONAL_HEADER.DllCharacteristics & 0x40)},
            "source_reference": {"repository": "https://github.com/OGSR/OGSR-Engine",
                                 "tag": "3.612_SoC",
                                 "commit": "68fbac8a952c27623831785abfca7e3dcbc13730",
                                 "exact_binary_source_match": False},
            "roles": roles,
            "limitations": ["No PDB access or game execution",
                            "Source-informed semantic candidates; ABI and object ownership not validated",
                            "Unwind entries identify code ranges, not original source functions",
                            "Literal LEA anchors and direct-call patterns only; missing is inconclusive",
                            "Existence, enumeration, cleanup and live updates require separate adapters"]}


def verify(profile, path):
    if profile.get("schema_version") != SCHEMA or profile.get("purpose") != "offline_discovery_only":
        raise ValueError("Unsupported discovery profile")
    if profile.get("hook_installation_allowed") is not False:
        raise ValueError("Discovery profile must not authorize hook installation")
    # Hash first: a different executable must undergo discovery again.
    digest = hashlib.sha256(Path(path).read_bytes()).hexdigest()
    if digest != profile["image"]["sha256"]:
        raise ValueError("Executable SHA256 differs from profile")
    fresh = scan(path)
    if profile["roles"] != fresh["roles"]:
        raise ValueError("Discovery evidence or fingerprints differ from current analysis")
    return {"verified": True, "hook_installation_allowed": False,
            "sha256": digest, "meaning": "Profile reproduces static analysis; runtime ABI remains unverified"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    scanner = sub.add_parser("scan")
    scanner.add_argument("image", type=Path)
    scanner.add_argument("--output", required=True, type=Path)
    checker = sub.add_parser("verify")
    checker.add_argument("image", type=Path)
    checker.add_argument("profile", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "scan":
            if args.output.resolve() == args.image.resolve():
                raise ValueError("Profile output cannot replace the input executable")
            result = scan(args.image)
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
            print(json.dumps({"profile": str(args.output), "roles": {
                name: {"status": role["status"], "rvas": [c["rva"] for c in role["candidates"]]}
                for name, role in result["roles"].items()}}, indent=2))
        else:
            print(json.dumps(verify(json.loads(args.profile.read_text(encoding="utf-8")), args.image), indent=2))
    except (ValueError, OSError, pefile.PEFormatError, KeyError, struct.error, cs.CsError) as error:
        print(str(error), file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
