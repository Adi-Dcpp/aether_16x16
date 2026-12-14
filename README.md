# AETHER-16

AETHER-16 is an educational 16-bit CPU emulator, assembler, command-line
debugger, and Qt/QML playground written in C++20.

It includes a two-pass assembler, 16 general-purpose registers, a 64 KiB memory map, an instruction-level CPU emulator, and the `.aex` executable format.

## Features

- 16-bit register architecture with `R0` through `R15`
- 64 KiB address space
- Flash, RAM, and MMIO memory regions
- Little-endian 8-bit and 16-bit memory access
- Two-pass assembly
- Labels and forward-resolved constants
- Decimal, hexadecimal, binary, character, and signed literals
- `.aex` executable format
- Normal execution and an interactive CLI debugger
- Breakpoints, register display, memory dump, single-step, and instruction inspection
- Execution limit for infinite-loop protection

## Documentation

- [Assembly Language Guide](docs/assembly-language.md)
- [Architecture, Memory, and ISA Reference](docs/architecture-and-isa.md)
- [AEX Executable Format](docs/aex-format.md)

## Requirements

### Linux

- C++20 compiler such as GCC or Clang
- CMake 3.16 or newer
- Ninja or Make
- Qt 6.2 or newer with Quick, Quick Controls 2, and Widgets (for the GUI)

Ubuntu/Debian packages:

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev \
  qt6-declarative-dev qml6-module-qtquick \
  qml6-module-qtquick-controls qml6-module-qtquick-layouts
```

### Windows

Install Visual Studio 2022 with the C++ build tools and CMake, plus Qt 6.2 or
newer with the Quick, Quick Controls 2, and Widgets components. Use a Qt kit
built for the same compiler as Visual Studio. If CMake cannot locate Qt, set
`CMAKE_PREFIX_PATH` to the kit directory, for example
`C:/Qt/6.x.x/msvc2022_64`.

### macOS

```bash
xcode-select --install
brew install cmake ninja
```

Install Qt 6.2 or newer with Quick, Quick Controls 2, and Widgets using the Qt installer.

## Build

From the repository root:

```bash
cmake -S . -B build -G Ninja
cmake --build build
```

For a multi-configuration generator such as Visual Studio:

```bash
cmake -S . -B build
cmake --build build --config Release
```

The default build creates `aether_cli` and `aether_playground`. To build only the CLI without Qt installed:

```bash
cmake -S . -B build -DAETHER_BUILD_QML=OFF
cmake --build build
```

Run the registered tests after building the GUI:

```bash
ctest --test-dir build --output-on-failure
```

The current CTest suite checks the GUI bridge's source-file workflow and `.aex`
output location. It does not provide comprehensive CPU or assembler test
coverage.

The build produces:

```text
build/aether_cli
build/aether_playground
```

On Windows, executables have the `.exe` extension and may be under a configuration directory such as `build/Release`.

## Quick Start

Save the following as `hello.asm` in the repository root:

```asm
.equ LIMIT, 3

    MOV R0, 0
    MOV R1, LIMIT

loop:
    ADD R0, R1
    DEC R1
    JNZ loop
    HALT
```

Assemble and run it:

```bash
./build/aether_cli hello.asm
```

The CLI writes `hello.aex` beside the source file. Load the executable directly with:

```bash
./build/aether_cli hello.aex
```

## Interactive Debugger

```bash
./build/aether_cli --debug hello.asm
```

| Command | Description |
|---|---|
| `step [n]`, `s [n]` | Execute `n` instructions; default 1 |
| `run`, `c` | Run until HALT, fault, breakpoint, or execution limit |
| `regs`, `r` | Print PC, SP, flags, cycles, halt state, and registers |
| `next`, `n` | Inspect the instruction at PC |
| `mem <addr> [len]` | Dump memory; default length is 16 |
| `break <addr>`, `b <addr>` | Toggle a breakpoint |
| `reset` | Reset the CPU and restart at the entry point |
| `help`, `h` | Show debugger help |
| `quit`, `q` | Exit the debugger |

Examples:

```text
break 0x005A
mem 0x8000 10
step 20
run
```

## QML Playground

Launch the GUI after building:

```bash
./build/aether_playground
```

Choose a preset or edit assembly, then use **Open .asm**, **Save**, or **Save
As** to manage source files. **Assemble & Load** saves the matching `.aex` in
the same folder as the `.asm` file before loading it. Use **Step** or **Run**
to execute and inspect CPU registers and memory. Shortcuts: `Ctrl+N` creates a
source file, `Ctrl+O` opens one, `Ctrl+S` saves, `Ctrl+Shift+S` saves as,
`Ctrl+Enter` assembles, `F10` steps, and `F5` runs. The editor asks before
discarding unsaved changes. File pickers use Qt's non-native Widgets dialogs to
avoid platform-specific native-dialog crashes.

## CLI Reference

```text
Usage: aether_cli [--debug|-d] <program.asm|program.txt|program.aex>
```

```bash
./build/aether_cli program.asm
./build/aether_cli program.txt
./build/aether_cli program.aex
./build/aether_cli --debug program.asm
./build/aether_cli -d program.aex
./build/aether_cli --help
```

- `.aex` files are loaded directly.
- Source files are assembled and written beside the source as a `.aex` file.
- The source extension is replaced. For example, `program.txt` becomes `program.aex`.
- Normal execution stops on HALT or fault.
- Normal execution and the CLI debugger's `run` command stop after 10 million instructions.
- Each GUI **Run** action is capped at 100,000 instructions.

The GUI includes built-in presets for a Fibonacci loop, RAM access, stack and subroutine operations, and a Flash write fault.

## Project Structure

```text
.
├── app/                 CLI, GUI, and debugger
├── docs/                Detailed project documentation
├── include/aether/      Public headers
├── src/                 Core implementation
├── CMakeLists.txt
└── README.md
```

## C++ Library API

The core can also be used directly:

```cpp
#include "aether/assembler.hpp"
#include "aether/cpu.hpp"
#include "aether/memory.hpp"
#include "aether/aex.hpp"

int main()
{
    aether::memory::Memory memory;
    const auto result =
        aether::asmbl::assemble_source("MOV R0, 42\nHALT\n");

    if (!result.ok())
        return 1;

    if (!memory.load_bytes(
            result.aex_image.header.load_address,
            result.code.data(),
            result.code.size()))
        return 1;

    aether::cpu::Cpu cpu(memory);
    cpu.state().pc = result.aex_image.header.entry_point;

    while (!cpu.state().halted)
    {
        const auto step = cpu.step();
        if (!step.ok())
            return 1;
    }
}
```

## Troubleshooting

### Assembly diagnostics

```text
filename.asm:line:column: error: message
```

Fix the reported source location and assemble again.

### Execution limit reached

The program probably contains an infinite loop or an incorrect branch target:

```bash
./build/aether_cli --debug program.asm
```

### Bus fault

Possible causes include:

- Writing to Flash
- Reading or writing across a memory-region boundary
- A 16-bit read at `0xFFFF`
- An invalid indirect address
- Stack misuse

Use `regs`, `next`, `mem`, `break`, and `step`.

## Distribution

This project currently provides source builds, not OS-specific installers or
self-contained application bundles. Distributing the GUI requires a separate
package for each target OS, with Qt's runtime and QML dependencies deployed.
See [Requirements](#requirements) before building from source.

## License

This project is distributed under the [MIT License](LICENSE).
