# `.aex` Executable Format

See also: [Architecture and ISA](architecture-and-isa.md) · [Assembly Language Guide](assembly-language.md) · [README](../README.md)

An AETHER-16 executable is a 16-byte header followed by a machine-code payload.

## Layout

| Offset | Size | Field |
|---:|---:|---|
| `0x00` | 4 | Magic: `AEX1` |
| `0x04` | 2 | Format version |
| `0x06` | 2 | ISA version |
| `0x08` | 2 | Entry point |
| `0x0A` | 2 | Load address |
| `0x0C` | 4 | Code size |
| `0x10` | code size | Machine-code payload |

All numeric fields use little-endian byte order.

## Constants

```text
Magic          "AEX1"
Format version 0x0001
ISA version    0x0001
Header size    16 bytes
```

## Header Structure

```cpp
struct Header
{
    std::array<char, 4> magic;
    std::uint16_t format_version;
    std::uint16_t isa_version;
    std::uint16_t entry_point;
    std::uint16_t load_address;
    std::uint32_t code_size;
};
```

## Build Behavior

The CLI assembles source files automatically and replaces the source extension with `.aex`:

```bash
./build/aether_cli program.asm
```

This writes `program.aex` beside the source. The image is written only if assembly succeeds.

The GUI saves the matching `.aex` beside the saved `.asm` file when **Assemble & Load** succeeds.

For example, `program.txt` produces `program.aex`.

The image can be loaded directly:

```bash
./build/aether_cli program.aex
```

## Loader Validation

The loader verifies:

1. File size is at least 16 bytes.
2. Magic is `AEX1`.
3. Format version is supported.
4. ISA version is supported.
5. Code size is not zero.
6. File size equals header plus payload.
7. Payload fits in the 64 KiB address space.
8. Memory loading succeeds.

The loader does not check whether the entry point falls inside the payload. If it points to an address that does not contain a valid program, execution may fault or run unintended instructions.

## Payload Layout

The payload contains little-endian 16-bit instruction words.

Each base instruction word is encoded as:

```text
bits 15-10: opcode
bits  9-6:  rd register
bits  5-2:  rs register
bits  1-0:  address mode
```

Immediate and direct-memory instructions have a second 16-bit extension word.
