"""On-disk record framing shared by host, emulator and hardware checks."""
import struct
import zlib

# F3S3 appends WorldHistory just before the old record checksum.
LEVELS = 192
FIELDS = struct.Struct("<5I5f3I")
STATE_OFFSET = 12 + 4 * (3 * LEVELS + LEVELS // 32 + 1)
HISTORY_OFFSET = STATE_OFFSET + FIELDS.size
HISTORY_SIZE = 8 + 16 + LEVELS * (3 * 4 + 2 * 2)
SIZES = {b"F3S2": HISTORY_OFFSET + 4, b"F3S3": HISTORY_OFFSET + HISTORY_SIZE + 4}
# Controller route through the revised Arch and Two Walls pickups.
FOUR_WRITES = 110


def valid_record(data):
    return (len(data) == SIZES.get(data[:4]) and
            struct.unpack_from("<I", data, len(data) - 4)[0] == zlib.crc32(data[:-4]))


def record(data):
    if not valid_record(data):
        raise ValueError("Invalid FEZ slot version, size or checksum")
    _, serial, slot = struct.unpack_from("<4sII", data)
    if serial == 0 or slot >= 3:
        raise ValueError("Invalid FEZ slot number or serial")
    return serial, slot, FIELDS.unpack_from(data, STATE_OFFSET)

