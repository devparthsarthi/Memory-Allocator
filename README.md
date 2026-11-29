# Windows Memory Allocator

A custom dynamic memory allocator implemented in C for Windows. The project demonstrates how memory allocation and deallocation can be managed using a linked list of memory blocks and the Windows Virtual Memory API.

## Overview

This project implements a basic memory allocator rather than relying directly on the standard C allocation functions. It uses the **First Fit** strategy to find reusable free blocks and manages allocated memory through block headers.

Windows-specific APIs are used to acquire and release memory regions, while a Windows critical section protects shared allocator metadata.

## Features

- **First Fit allocation:** Finds the first free block large enough for a request.
- **Block splitting:** Splits a larger free block when the remaining space can hold another block header and a usable payload.
- **Block coalescing:** Merges physically adjacent free blocks that belong to the same memory region.
- **Memory reuse:** Reuses previously freed blocks.
- **16-byte alignment:** Rounds requested allocation sizes up to the allocator's alignment boundary.
- **Region management:** Obtains memory regions with `VirtualAlloc()`.
- **Memory release:** Returns a completely free region to Windows with `VirtualFree()`.
- **Calloc-style allocation:** Allocates memory and initializes it to zero.
- **Realloc-style resizing:** Resizes allocations while preserving existing data.
- **Thread synchronization:** Uses `CRITICAL_SECTION` to protect allocator metadata.
- **Memory-list display:** Prints block addresses, sizes, allocation states, region information, and linked-list pointers.

## Technologies

| Technology | Purpose |
|---|---|
| C | Allocator implementation |
| Windows API | Virtual memory and synchronization |
| `VirtualAlloc()` | Reserve and commit memory regions |
| `VirtualFree()` | Release memory regions |
| `CRITICAL_SECTION` | Synchronize access to allocator metadata |
| GCC / MinGW-w64 | Compile the program |
| Visual Studio Code | Development environment |
| Git and GitHub | Version control and source hosting |

## How It Works

1. A request is rounded up to the allocator's alignment boundary.
2. The allocator searches the linked list using First Fit.
3. If a suitable free block is found, it is reused.
4. If the selected block is large enough to leave a valid remainder, it is split.
5. If no suitable block exists, the allocator obtains another memory region using `VirtualAlloc()`.
6. When a block is freed, it is marked as free.
7. Adjacent free blocks in the same region are coalesced.
8. When a whole region becomes one free block, the allocator attempts to release it using `VirtualFree()`.

## Memory Block Layout

Each block begins with a header containing allocator metadata, followed by the payload returned to the caller.

```text
+---------------------------+
|       Block Header        |
|---------------------------|
| Size                      |
| Free / allocated status   |
| Next block pointer        |
| Region base address       |
| Region size               |
+---------------------------+
|        User Data          |
+---------------------------+
```

## Project Structure

```text
Memory-Allocator/
├── Memory Allocator.c
├── README.md
└── .gitignore
```

## Build and Run

### Prerequisites

- Windows 10 or Windows 11
- GCC compiler through MinGW-w64
- Visual Studio Code (optional)

### 1. Clone the repository

```bash
git clone https://github.com/devparthsarthi/Memory-Allocator.git
cd Memory-Allocator
```

### 2. Compile

```powershell
gcc -Wall -Wextra -std=c11 "Memory Allocator.c" -o allocator.exe
```

### 3. Run

```powershell
.\allocator.exe
```

Windows application-control or Smart App Control policies may block locally compiled unsigned executables. Follow the Windows security administrator's approved process rather than disabling security controls to run the program.

## Tests Demonstrated

The sample program exercises:

- Allocation of multiple blocks
- Splitting unused space
- Freeing adjacent blocks and coalescing them
- Reusing a merged free block
- Zero-initialized allocation with `mm_calloc()`
- Growing and shrinking allocations with `mm_realloc()`
- Releasing fully free memory regions

## Limitations

- This is an educational allocator, not a production replacement for the Windows heap or the C runtime allocator.
- The allocator uses a linked list, so searching for a free block is linear in the number of tracked blocks.
- Pointer validation is limited to exact payload pointers currently present in the allocator's list.
- The caller must coordinate ownership when multiple threads use the same allocation; internal locking does not make simultaneous operations on one pointer safe.
- The allocator does not implement advanced placement strategies such as Best Fit or Worst Fit.

## Author

**Parthsarthi Sharma**

GitHub: [@devparthsarthi](https://github.com/devparthsarthi)

---

This project is intended for learning low-level memory management, allocation strategies, fragmentation, pointer arithmetic, and Windows system programming in C.
