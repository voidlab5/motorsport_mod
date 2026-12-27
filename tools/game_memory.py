"""Read the running title's memory, read only.

The title is mapped into larp.exe at a base that changes, so an address from
docs/ or Ghidra is turned into the live one with va(). Nothing here can write:
the process is opened for reading and querying alone.

    from game_memory import Game
    game = Game()            # the running larp.exe
    game.u32(game.va(0x14ab83eb8))
"""
import ctypes
import struct
import subprocess
from ctypes import wintypes

# The image base the docs and Ghidra use.
PREFERRED = 0x140000000
# The mapped image's own time stamp for title 1.0.2.1.
STAMP = 0x6AF783D4
_k32 = ctypes.WinDLL("kernel32", use_last_error=True)
_k32.OpenProcess.restype = wintypes.HANDLE
_k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
_k32.ReadProcessMemory.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p,
                                   ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
_k32.ReadProcessMemory.restype = wintypes.BOOL
_QUERY, _READ = 0x0400, 0x0010


class _Region(ctypes.Structure):
    _fields_ = [("BaseAddress", ctypes.c_void_p), ("AllocationBase", ctypes.c_void_p),
                ("AllocationProtect", wintypes.DWORD), ("PartitionId", wintypes.WORD),
                ("RegionSize", ctypes.c_size_t), ("State", wintypes.DWORD),
                ("Protect", wintypes.DWORD), ("Type", wintypes.DWORD)]


_k32.VirtualQueryEx.restype = ctypes.c_size_t
_k32.VirtualQueryEx.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.POINTER(_Region), ctypes.c_size_t]
_COMMIT, _NOACCESS_OR_GUARD = 0x1000, 0x101


def larp_pid():
    out = subprocess.run(["tasklist", "/FI", "IMAGENAME eq larp.exe", "/FO", "CSV", "/NH"],
                         capture_output=True, text=True, check=True).stdout
    pids = [int(line.split('","')[1]) for line in out.splitlines() if line.startswith('"larp.exe"')]
    if len(pids) != 1:
        raise RuntimeError(f"expected one running larp.exe, found {len(pids)}")
    return pids[0]


class Game:
    def __init__(self, pid=None):
        self.pid = pid or larp_pid()
        self.handle = _k32.OpenProcess(_QUERY | _READ, False, self.pid)
        if not self.handle:
            raise OSError(ctypes.get_last_error(), "cannot open the game for reading")
        self.base = self._find_image()

    def _find_image(self):
        region, address = _Region(), 0
        while address < 0x7FFFFFFFFFFF and _k32.VirtualQueryEx(
                self.handle, address, ctypes.byref(region), ctypes.sizeof(region)):
            start = region.BaseAddress or 0
            if region.State == _COMMIT and start == (region.AllocationBase or 0) and \
                    not region.Protect & _NOACCESS_OR_GUARD:
                head = self.read(start, 0x400)
                if head and head[:2] == b"MZ":
                    pe = struct.unpack_from("<I", head, 0x3C)[0]
                    if pe < 0x300 and struct.unpack_from("<I", head, pe + 8)[0] == STAMP:
                        return start
            address = start + region.RegionSize
        raise RuntimeError("the title 1.0.2.1 is not mapped in this process")

    def va(self, address):
        """The live address of one written for the preferred base."""
        return address - PREFERRED + self.base

    def read(self, address, size):
        """The bytes, or None when the range cannot be read."""
        if not address or size <= 0:
            return None
        buffer = ctypes.create_string_buffer(size)
        got = ctypes.c_size_t()
        ok = _k32.ReadProcessMemory(self.handle, ctypes.c_void_p(address), buffer, size, ctypes.byref(got))
        return buffer.raw if ok and got.value == size else None

    def _number(self, address, form):
        raw = self.read(address, struct.calcsize(form))
        return struct.unpack(form, raw)[0] if raw else None

    def u8(self, address):
        return self._number(address, "<B")

    def u16(self, address):
        return self._number(address, "<H")

    def u32(self, address):
        return self._number(address, "<I")

    def u64(self, address):
        return self._number(address, "<Q")

    def f32(self, address):
        return self._number(address, "<f")


def joaat(text):
    """The title's name hash: case does not matter."""
    value = 0
    for char in text.lower().encode():
        value = (value + char) & 0xFFFFFFFF
        value = (value + (value << 10)) & 0xFFFFFFFF
        value ^= value >> 6
    value = (value + (value << 3)) & 0xFFFFFFFF
    value ^= value >> 11
    return (value + (value << 15)) & 0xFFFFFFFF
