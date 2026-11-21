# record_flash

Raw access to the two internal flash sectors that hold the Specter DIY record
store on the STM32F469. The module is the board backend for
[`RecordStore`](../../../src/specter/core/storage/README.md#record-store);
it knows nothing about records, only about sectors.

The region is taken from the linker symbols `_specter_records_start` and
`_specter_records_end`, which the F469 linker scripts define over the
`FLASH_RECORDS` region (sectors 2 and 3). The sector size comes from the
port's flash sector table (`flash_get_sector_info`). The module refuses every
access when the region is not exactly two equal, sector-aligned sectors, so a
changed linker script cannot make it write elsewhere. The addresses are listed in the
[F469 memory layout](../../../docs/boards/f469/memory-layout.md#internal-flash).

```py
import record_flash

record_flash.SECTOR_SIZE                 # 16384 on the F469, from the sector table
record_flash.PROGRAM_SIZE                # 4, the flash word that program writes
record_flash.read(sector, offset, length)    # bytes
record_flash.program(sector, offset, data)   # offset and length multiples of PROGRAM_SIZE
record_flash.erase(sector)
```

`sector` is 0 or 1. Accesses outside the sector raise `ValueError`.
`program` writes word by word through the port's `flash_write`, so it can only
clear bits, and raises `OSError` when the flash controller reports an error.
After programming it resets the ART data cache, because the cache is not
updated by programming and a readback would otherwise return stale data.

The module is compiled only for `STM32F469xx` (see `micropython.mk`).
