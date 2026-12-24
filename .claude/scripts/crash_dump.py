#
# Created by Monika on 29.11.2026.
#
# Read-only analysis of an SREngine Windows minidump: exception, faulting thread, a heuristic stack scan
# and symbolization of engine addresses through MSVC linker .map files (exact when the map belongs to the
# crashed binary, otherwise by matching machine code against a binary that has a map). With a matching
# .pdb and cdb.exe installed it also prints the real call stack from cdb.
#
# Usage: python .claude/scripts/crash_dump.py [<dump.dmp>] [--binary <crashed exe/dll>] [--map <file.map>]...
#                                             [--symbols <pdb dir>] [--all-threads] [--depth 48]

import argparse
import bisect
import ctypes
import glob
import os
import re
import struct
import subprocess
import sys

ROOT_DIRECTORY = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

LOCAL_APP_DATA = os.environ.get("LOCALAPPDATA", "")
DUMP_LOCATIONS = [
    os.path.join(LOCAL_APP_DATA, "SpaRcle-Studio", "SREngine", "Logs", "*.dmp"),
    os.path.join(LOCAL_APP_DATA, "CrashDumps", "SREngine*.dmp"),
    os.path.join(os.environ.get("TEMP", ""), "SREngine-crash-*.dmp"),
]

CDB_LOCATIONS = [
    r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe",
    r"C:\Program Files\Windows Kits\10\Debuggers\x64\cdb.exe",
]

EXCEPTION_NAMES = {
    0xC0000005: "ACCESS_VIOLATION",
    0xC0000374: "HEAP_CORRUPTION",
    0xC0000409: "STACK_BUFFER_OVERRUN / fail-fast (__fastfail, abort, std::terminate in some CRTs)",
    0xC00000FD: "STACK_OVERFLOW",
    0xC000001D: "ILLEGAL_INSTRUCTION",
    0xC0000094: "INTEGER_DIVIDE_BY_ZERO",
    0x80000003: "BREAKPOINT (assert / __debugbreak)",
    0xE06D7363: "C++ exception",
    0xC0000602: "UNKNOWN_EXCEPTION / fail-fast",
}

ENGINE_MODULE_PATTERN = re.compile(r"^(SREngine.*|Utils|Graphics|Engine|Physics|Navigation|Audio|ImmediateGUI|Scripting)\.(exe|dll)$", re.IGNORECASE)


class Dump:
    def __init__(self, path):
        with open(path, "rb") as file:
            self.data = file.read()

        signature, _, streamCount, directoryRva = struct.unpack_from("<IIII", self.data, 0)
        if signature != 0x504D444D:
            raise ValueError(f"{path} is not a minidump")

        self.streams = {}
        for index in range(streamCount):
            streamType, size, rva = struct.unpack_from("<III", self.data, directoryRva + index * 12)
            self.streams.setdefault(streamType, (size, rva))

        self.modules = self.ReadModules()
        self.threads = self.ReadThreads()
        self.threadNames = self.ReadThreadNames()
        self.memory = self.ReadMemoryRanges()

    def ReadString(self, rva):
        length = struct.unpack_from("<I", self.data, rva)[0]
        return self.data[rva + 4:rva + 4 + length].decode("utf-16le", errors="replace")

    def ReadModules(self):
        modules = []
        if 4 not in self.streams:
            return modules
        _, rva = self.streams[4]
        count = struct.unpack_from("<I", self.data, rva)[0]
        for index in range(count):
            offset = rva + 4 + index * 108
            base, size, _, timestamp, nameRva = struct.unpack_from("<QIIII", self.data, offset)
            cvSize, cvRva = struct.unpack_from("<II", self.data, offset + 76)
            pdbPath = None
            if cvSize >= 24 and self.data[cvRva:cvRva + 4] == b"RSDS":
                pdbPath = self.data[cvRva + 24:cvRva + cvSize].split(b"\0")[0].decode("utf-8", errors="replace")
            modules.append({"base": base, "size": size, "timestamp": timestamp, "path": self.ReadString(nameRva), "pdb": pdbPath})
        modules.sort(key=lambda module: module["base"])
        return modules

    def ReadThreads(self):
        threads = {}
        if 3 not in self.streams:
            return threads
        _, rva = self.streams[3]
        count = struct.unpack_from("<I", self.data, rva)[0]
        for index in range(count):
            offset = rva + 4 + index * 48
            threadId = struct.unpack_from("<I", self.data, offset)[0]
            stackStart, stackSize, stackRva = struct.unpack_from("<QII", self.data, offset + 24)
            contextSize, contextRva = struct.unpack_from("<II", self.data, offset + 40)
            threads[threadId] = {"stackStart": stackStart, "stackSize": stackSize, "stackRva": stackRva,
                                 "context": self.data[contextRva:contextRva + contextSize]}
        return threads

    def ReadThreadNames(self):
        names = {}
        if 24 not in self.streams:
            return names
        _, rva = self.streams[24]
        count = struct.unpack_from("<I", self.data, rva)[0]
        for index in range(count):
            threadId, nameRva = struct.unpack_from("<IQ", self.data, rva + 4 + index * 12)
            names[threadId] = self.ReadString(nameRva)
        return names

    def ReadMemoryRanges(self):
        ranges = []
        if 9 in self.streams:
            _, rva = self.streams[9]
            count, baseRva = struct.unpack_from("<QQ", self.data, rva)
            current = baseRva
            for index in range(count):
                start, size = struct.unpack_from("<QQ", self.data, rva + 16 + index * 16)
                ranges.append((start, size, current))
                current += size
        if 5 in self.streams:
            _, rva = self.streams[5]
            count = struct.unpack_from("<I", self.data, rva)[0]
            for index in range(count):
                start, size, dataRva = struct.unpack_from("<QII", self.data, rva + 4 + index * 16)
                ranges.append((start, size, dataRva))
        ranges.sort()
        return ranges

    def ReadMemory(self, address, size):
        for start, rangeSize, rva in self.memory:
            if start <= address < start + rangeSize:
                offset = rva + (address - start)
                return self.data[offset:offset + min(size, start + rangeSize - address)]
        return b""

    def FindModule(self, address):
        for module in self.modules:
            if module["base"] <= address < module["base"] + module["size"]:
                return module
        return None

    def Exception(self):
        if 6 not in self.streams:
            return None
        _, rva = self.streams[6]
        threadId = struct.unpack_from("<I", self.data, rva)[0]
        code, flags, _, address, parameterCount = struct.unpack_from("<IIQQI", self.data, rva + 8)
        parameters = struct.unpack_from("<15Q", self.data, rva + 8 + 32)[:parameterCount]
        contextSize, contextRva = struct.unpack_from("<II", self.data, rva + 8 + 152)
        return {"thread": threadId, "code": code, "address": address, "parameters": parameters,
                "context": self.data[contextRva:contextRva + contextSize]}


class PeImage:
    def __init__(self, path):
        with open(path, "rb") as file:
            self.data = file.read()
        peOffset = struct.unpack_from("<I", self.data, 0x3C)[0]
        sectionCount = struct.unpack_from("<H", self.data, peOffset + 6)[0]
        self.timestamp = struct.unpack_from("<I", self.data, peOffset + 8)[0]
        optionalSize = struct.unpack_from("<H", self.data, peOffset + 20)[0]
        self.sections = []
        for index in range(sectionCount):
            offset = peOffset + 24 + optionalSize + index * 40
            name = self.data[offset:offset + 8].rstrip(b"\0").decode(errors="replace")
            virtualSize, virtualAddress, rawSize, rawPointer = struct.unpack_from("<IIII", self.data, offset + 8)
            self.sections.append((name, virtualAddress, virtualSize, rawPointer, rawSize))

    def Text(self):
        for name, virtualAddress, virtualSize, rawPointer, rawSize in self.sections:
            if name == ".text":
                return virtualAddress, self.data[rawPointer:rawPointer + min(virtualSize, rawSize)]
        return 0, b""

    def Read(self, rva, size):
        for _, virtualAddress, virtualSize, rawPointer, rawSize in self.sections:
            if virtualAddress <= rva < virtualAddress + min(virtualSize, rawSize):
                offset = rawPointer + rva - virtualAddress
                return self.data[offset:offset + size]
        return b""


class MapFile:
    SYMBOL_PATTERN = re.compile(r"^\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{8,16})\s", re.MULTILINE)

    def __init__(self, path):
        self.path = path
        with open(path, encoding="utf-8", errors="replace") as file:
            text = file.read()
        timestampMatch = re.search(r"Timestamp is ([0-9a-fA-F]+)", text)
        baseMatch = re.search(r"Preferred load address is ([0-9a-fA-F]+)", text)
        self.timestamp = int(timestampMatch.group(1), 16) if timestampMatch else None
        preferredBase = int(baseMatch.group(1), 16) if baseMatch else 0
        symbols = {}
        for match in self.SYMBOL_PATTERN.finditer(text):
            address = int(match.group(2), 16)
            if address >= preferredBase:
                symbols.setdefault(address - preferredBase, match.group(1))
        self.symbols = sorted(symbols.items())
        self.keys = [rva for rva, _ in self.symbols]

    def Lookup(self, rva):
        index = bisect.bisect_right(self.keys, rva) - 1
        if index < 0:
            return None
        return f"{Undecorate(self.symbols[index][1])}+0x{rva - self.symbols[index][0]:x}"


def Undecorate(name):
    if not name.startswith("?") or sys.platform != "win32":
        return name
    try:
        buffer = ctypes.create_string_buffer(2048)
        undecorateNameOnly = 0x1000
        if ctypes.windll.dbghelp.UnDecorateSymbolName(name.encode(), buffer, len(buffer), undecorateNameOnly):
            return buffer.value.decode(errors="replace")
    except (OSError, AttributeError):
        pass
    return name


def ModuleName(module):
    return re.split(r"[\\/]", module["path"])[-1]


def ModuleStem(module):
    return os.path.splitext(ModuleName(module))[0]


def IsEngineModule(module):
    return bool(ENGINE_MODULE_PATTERN.match(ModuleName(module)))


def FindMaps(module, explicitMaps):
    stem = ModuleStem(module).lower()
    candidates = list(explicitMaps)
    candidates.append(os.path.splitext(module["path"])[0] + ".map")
    candidates += glob.glob(os.path.join(ROOT_DIRECTORY, "cmake-build-*", "Bin", "*.map"))
    candidates += glob.glob(os.path.join(ROOT_DIRECTORY, "cmake-build-*", "Bin", "**", "*.map"), recursive=True)
    unique = []
    for path in candidates:
        if os.path.isfile(path) and path not in unique:
            unique.append(path)
    # A packed or renamed release exe keeps the engine code of SREngine_*.exe, so any engine executable map is a candidate.
    def Relevant(path):
        mapStem = os.path.splitext(os.path.basename(path))[0].lower()
        if mapStem == stem:
            return True
        return stem.startswith("srengine") and mapStem.startswith("srengine")
    return [path for path in unique if path in explicitMaps or Relevant(path)]


class Symbolizer:
    def __init__(self, module, binaryPath, mapPaths, quiet=False):
        self.module = module
        self.exactMap = None
        self.fuzzyMap = None
        self.crashedImage = None
        self.referenceImage = None
        self.notes = []

        if binaryPath and os.path.isfile(binaryPath):
            try:
                image = PeImage(binaryPath)
            except (OSError, struct.error):
                image = None
            if image and image.timestamp == module["timestamp"]:
                self.crashedImage = image
            elif image:
                self.notes.append(f"binary {binaryPath} has another timestamp (0x{image.timestamp:x} != 0x{module['timestamp']:x}), not used")

        if quiet:
            return

        maps = [MapFile(path) for path in mapPaths]
        for mapFile in maps:
            if mapFile.timestamp == module["timestamp"]:
                self.exactMap = mapFile
                self.notes.append(f"exact map: {mapFile.path}")
                return

        if not self.crashedImage:
            self.notes.append("no exact map and the crashed binary is not available: only module+offset")
            return

        # Same sources built with other flags: functions keep most of their machine code, only call/rip displacements move.
        for mapFile in sorted(maps, key=lambda item: -os.path.getmtime(item.path)):
            referenceBinary = os.path.splitext(mapFile.path)[0] + ".exe"
            if not os.path.isfile(referenceBinary):
                referenceBinary = os.path.splitext(mapFile.path)[0] + ".dll"
            if not os.path.isfile(referenceBinary):
                continue
            referenceImage = PeImage(referenceBinary)
            if referenceImage.timestamp != mapFile.timestamp:
                continue
            self.fuzzyMap = mapFile
            self.referenceImage = referenceImage
            self.notes.append(f"no exact map, matching code against {referenceBinary} (results marked '~' are guesses)")
            break

        if not self.fuzzyMap:
            self.notes.append("no exact map and no map with its binary for code matching: only module+offset")

    def IsAfterCall(self, rva):
        if not self.crashedImage:
            return None
        before = self.crashedImage.Read(rva - 7, 7)
        if len(before) < 7:
            return False
        if before[2] == 0xE8:
            return True
        if before[1] == 0xFF and (before[2] & 0x38) == 0x10:
            return True
        if before[0] == 0xFF and (before[1] & 0x38) == 0x10:
            return True
        if before[4] == 0xFF and (before[5] & 0x38) == 0x10:
            return True
        if before[5] == 0xFF and (before[6] & 0x38) == 0x10:
            return True
        return False

    def Lookup(self, rva):
        if self.exactMap:
            return self.exactMap.Lookup(rva)
        if not self.fuzzyMap:
            return None

        textRva, crashedText = self.crashedImage.Text()
        referenceTextRva, referenceText = self.referenceImage.Text()
        offset = rva - textRva
        votes = {}
        for begin, end in ((0, 16), (0, 10), (-26, -5), (-18, -5), (5, 20), (-40, -24)):
            pattern = crashedText[offset + begin:offset + end] if offset + begin >= 0 else b""
            if len(pattern) < 8:
                continue
            found = [match.start() for match in re.finditer(re.escape(pattern), referenceText)][:4]
            if 0 < len(found) <= 3:
                for position in found:
                    candidate = position - begin + referenceTextRva
                    votes[candidate] = votes.get(candidate, 0) + 1
        if not votes:
            return None
        candidate, count = max(votes.items(), key=lambda item: item[1])
        return f"~{self.fuzzyMap.Lookup(candidate)} (votes {count})"


def FindNewestDump():
    dumps = []
    for pattern in DUMP_LOCATIONS:
        dumps += glob.glob(pattern)
    return max(dumps, key=os.path.getmtime) if dumps else None


def ContextRegisters(context):
    if len(context) < 0x100:
        return None, None
    return struct.unpack_from("<Q", context, 0xF8)[0], struct.unpack_from("<Q", context, 0x98)[0]


def DescribeAddress(dump, symbolizers, address):
    module = dump.FindModule(address)
    if not module:
        return f"0x{address:x}"
    rva = address - module["base"]
    text = f"{ModuleName(module)}+0x{rva:x}"
    symbolizer = symbolizers.get(module["base"])
    if symbolizer:
        symbol = symbolizer.Lookup(rva)
        if symbol:
            text += f"  {symbol}"
    return text


def ScanStack(dump, symbolizers, threadId, stackPointer, depth):
    thread = dump.threads.get(threadId)
    memory = dump.ReadMemory(stackPointer, 0x8000) if stackPointer else b""
    if not memory and thread:
        memory = dump.data[thread["stackRva"]:thread["stackRva"] + thread["stackSize"]]
    printed = 0
    for offset in range(0, len(memory) - 7, 8):
        value = struct.unpack_from("<Q", memory, offset)[0]
        module = dump.FindModule(value)
        if not module:
            continue
        symbolizer = symbolizers.get(module["base"])
        afterCall = symbolizer.IsAfterCall(value - module["base"]) if symbolizer else None
        if afterCall is False:
            continue
        print(f"    [rsp+0x{offset:04x}] {DescribeAddress(dump, symbolizers, value)}")
        printed += 1
        if printed >= depth:
            break


def RunCdb(dumpPath, symbolsDirectory, modules):
    cdbPath = next((path for path in CDB_LOCATIONS if os.path.isfile(path)), None)
    pdbDirectories = []
    for module in modules:
        if module["pdb"] and os.path.isfile(module["pdb"]):
            pdbDirectories.append(os.path.dirname(module["pdb"]))
    if symbolsDirectory:
        pdbDirectories.insert(0, symbolsDirectory)
    if not pdbDirectories:
        print("\ncdb: no matching .pdb on disk (engine binaries without /DEBUG have none) - skipped")
        return
    if not cdbPath:
        print("\ncdb: cdb.exe not found (Windows SDK Debugging Tools) - skipped")
        return
    symbolPath = ";".join(dict.fromkeys(pdbDirectories))
    print(f"\n===== cdb call stack (symbols: {symbolPath})")
    result = subprocess.run([cdbPath, "-z", dumpPath, "-y", symbolPath, "-c", ".ecxr; kn 60; q"],
                            capture_output=True, text=True, errors="replace", timeout=300)
    lines = result.stdout.splitlines()
    start = next((index for index, line in enumerate(lines) if line.startswith(" # Child-SP")), None)
    print("\n".join(lines[start:] if start is not None else lines[-80:]))


def Main():
    parser = argparse.ArgumentParser(description="Read-only analysis of an SREngine minidump.")
    parser.add_argument("dump", nargs="?", help="minidump path (default: the newest SREngine dump)")
    parser.add_argument("--binary", action="append", default=[], help="crashed exe/dll, if it is not at the path recorded in the dump")
    parser.add_argument("--map", action="append", default=[], help="additional .map file")
    parser.add_argument("--symbols", help="directory with matching .pdb files for cdb")
    parser.add_argument("--all-threads", action="store_true", help="print the current instruction of every thread")
    parser.add_argument("--depth", type=int, default=48, help="max stack scan entries")
    arguments = parser.parse_args()

    dumpPath = arguments.dump or FindNewestDump()
    if not dumpPath or not os.path.isfile(dumpPath):
        print("crash_dump.py : no dump found. Searched: " + "; ".join(DUMP_LOCATIONS))
        return 2

    dump = Dump(dumpPath)
    print(f"dump: {dumpPath}")

    binaries = {os.path.basename(path).lower(): path for path in arguments.binary}
    symbolizers = {}
    for module in dump.modules:
        binaryPath = binaries.get(ModuleName(module).lower(), module["path"])
        if not IsEngineModule(module):
            # System and third-party binaries are read from disk only to filter stack values that do not follow a call.
            symbolizers[module["base"]] = Symbolizer(module, binaryPath, [], quiet=True)
            continue
        symbolizer = Symbolizer(module, binaryPath, FindMaps(module, arguments.map))
        symbolizers[module["base"]] = symbolizer
        pdbText = f", pdb: {module['pdb']}" if module["pdb"] else ", no pdb (built without /DEBUG)"
        print(f"module: {module['path']} timestamp 0x{module['timestamp']:x}{pdbText}")
        for note in symbolizer.notes:
            print(f"  {note}")

    exception = dump.Exception()
    if exception:
        name = EXCEPTION_NAMES.get(exception["code"], "?")
        threadName = dump.threadNames.get(exception["thread"], "")
        print(f"\nexception: 0x{exception['code']:08x} {name}")
        print(f"thread: {exception['thread']} {threadName}")
        print(f"address: {DescribeAddress(dump, symbolizers, exception['address'])}")
        if exception["parameters"]:
            print("parameters: " + ", ".join(f"0x{value:x}" for value in exception["parameters"]))
        if exception["code"] == 0xC0000005 and len(exception["parameters"]) >= 2:
            operation = {0: "read", 1: "write", 8: "execute"}.get(exception["parameters"][0], "?")
            print(f"access violation: {operation} at 0x{exception['parameters'][1]:x}")
        if exception["code"] == 0xC0000374:
            print("note: heap corruption is detected at a later free/alloc; the frames show where it was noticed, "
                  "the corrupting write (double free, use-after-free, overflow, data race) happened earlier, possibly in another thread")

        instruction, stackPointer = ContextRegisters(exception["context"])
        print(f"\nstack scan of thread {exception['thread']} (heuristic: return addresses found on the stack, top first):")
        ScanStack(dump, symbolizers, exception["thread"], stackPointer, arguments.depth)

    if arguments.all_threads:
        print("\nthreads:")
        for threadId, thread in dump.threads.items():
            instruction, _ = ContextRegisters(thread["context"])
            where = DescribeAddress(dump, symbolizers, instruction) if instruction else "?"
            print(f"  {threadId:>6} {dump.threadNames.get(threadId, ''):<24} {where}")

    RunCdb(dumpPath, arguments.symbols, dump.modules)
    return 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.exit(Main())
