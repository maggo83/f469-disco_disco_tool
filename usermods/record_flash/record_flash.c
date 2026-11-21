// Raw access to the two internal flash sectors reserved for the record store.
// The region comes from the linker symbols _specter_records_start and
// _specter_records_end. See README.md.

#include <string.h>

#include "py/mphal.h"
#include "py/runtime.h"
#include "py/mperrno.h"
#include "flash.h"

// The record store's design: one active sector and one spare.
#define RECORD_FLASH_SECTOR_COUNT (2)
// Programming writes whole flash words.
#define RECORD_FLASH_WORD_SIZE (sizeof(uint32_t))

extern uint8_t _specter_records_start[];
extern uint8_t _specter_records_end[];

// The sector size comes from the flash driver's sector table. The linker
// region must be exactly RECORD_FLASH_SECTOR_COUNT sectors of equal size,
// each starting on a sector boundary; otherwise every access fails.
static uint32_t record_flash_sector_size(void) {
    uint32_t base = (uint32_t)_specter_records_start;
    uint32_t start;
    uint32_t size;
    if (flash_get_sector_info(base, &start, &size) < 0 || start != base) {
        mp_raise_OSError(MP_EIO);
    }
    for (uint32_t i = 1; i < RECORD_FLASH_SECTOR_COUNT; i++) {
        uint32_t next_start;
        uint32_t next_size;
        if (flash_get_sector_info(base + i * size, &next_start, &next_size) < 0
            || next_start != base + i * size || next_size != size) {
            mp_raise_OSError(MP_EIO);
        }
    }
    if ((uint32_t)(_specter_records_end - _specter_records_start)
        != RECORD_FLASH_SECTOR_COUNT * size) {
        mp_raise_OSError(MP_EIO);
    }
    return size;
}

static uint32_t record_flash_address(mp_obj_t sector_in, mp_int_t offset, mp_int_t length) {
    mp_int_t sector = mp_obj_get_int(sector_in);
    mp_int_t sector_size = record_flash_sector_size();
    if (sector < 0 || sector >= RECORD_FLASH_SECTOR_COUNT
        || offset < 0 || length < 0 || offset > sector_size
        || length > sector_size - offset) {
        mp_raise_ValueError(MP_ERROR_TEXT("out of record region"));
    }
    return (uint32_t)_specter_records_start + sector * sector_size + offset;
}

// The ART data cache is not updated by programming; drop stale lines so a
// readback sees the flash contents.
static void record_flash_flush_data_cache(void) {
    if (FLASH->ACR & FLASH_ACR_DCEN) {
        __HAL_FLASH_DATA_CACHE_DISABLE();
        __HAL_FLASH_DATA_CACHE_RESET();
        __HAL_FLASH_DATA_CACHE_ENABLE();
    }
}

static mp_obj_t record_flash_read(mp_obj_t sector, mp_obj_t offset_in, mp_obj_t length_in) {
    mp_int_t offset = mp_obj_get_int(offset_in);
    mp_int_t length = mp_obj_get_int(length_in);
    uint32_t address = record_flash_address(sector, offset, length);
    return mp_obj_new_bytes((const byte *)address, length);
}
static MP_DEFINE_CONST_FUN_OBJ_3(record_flash_read_obj, record_flash_read);

static mp_obj_t record_flash_program(mp_obj_t sector, mp_obj_t offset_in, mp_obj_t data_in) {
    mp_int_t offset = mp_obj_get_int(offset_in);
    mp_buffer_info_t data;
    mp_get_buffer_raise(data_in, &data, MP_BUFFER_READ);
    if (offset % RECORD_FLASH_WORD_SIZE != 0 || data.len % RECORD_FLASH_WORD_SIZE != 0) {
        mp_raise_ValueError(MP_ERROR_TEXT("unaligned program"));
    }
    uint32_t address = record_flash_address(sector, offset, data.len);
    // flash_write reads whole words from the source, which may be unaligned.
    for (size_t i = 0; i < data.len; i += RECORD_FLASH_WORD_SIZE) {
        uint32_t word;
        memcpy(&word, (const uint8_t *)data.buf + i, sizeof(word));
        int ret = flash_write(address + i, &word, 1);
        if (ret != 0) {
            record_flash_flush_data_cache();
            mp_raise_OSError(-ret);
        }
    }
    record_flash_flush_data_cache();
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_3(record_flash_program_obj, record_flash_program);

static mp_obj_t record_flash_erase(mp_obj_t sector) {
    uint32_t address = record_flash_address(sector, 0, record_flash_sector_size());
    int ret = flash_erase(address);
    if (ret != 0) {
        mp_raise_OSError(-ret);
    }
    return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(record_flash_erase_obj, record_flash_erase);

// SECTOR_SIZE is only known at runtime, so the module serves it through
// __getattr__ instead of a constant in the globals table. MP_OBJ_NULL tells
// module_attr the name does not exist; raising here would also break the
// lookups import does for optional names such as __init__.
static mp_obj_t record_flash_getattr(mp_obj_t attr) {
    if (mp_obj_str_get_qstr(attr) == MP_QSTR_SECTOR_SIZE) {
        return mp_obj_new_int_from_uint(record_flash_sector_size());
    }
    return MP_OBJ_NULL;
}
static MP_DEFINE_CONST_FUN_OBJ_1(record_flash_getattr_obj, record_flash_getattr);

static const mp_rom_map_elem_t record_flash_globals_table[] = {
    { MP_ROM_QSTR(MP_QSTR___name__), MP_ROM_QSTR(MP_QSTR_record_flash) },
    { MP_ROM_QSTR(MP_QSTR___getattr__), MP_ROM_PTR(&record_flash_getattr_obj) },
    { MP_ROM_QSTR(MP_QSTR_PROGRAM_SIZE), MP_ROM_INT(RECORD_FLASH_WORD_SIZE) },
    { MP_ROM_QSTR(MP_QSTR_read), MP_ROM_PTR(&record_flash_read_obj) },
    { MP_ROM_QSTR(MP_QSTR_program), MP_ROM_PTR(&record_flash_program_obj) },
    { MP_ROM_QSTR(MP_QSTR_erase), MP_ROM_PTR(&record_flash_erase_obj) },
};
static MP_DEFINE_CONST_DICT(record_flash_globals, record_flash_globals_table);

const mp_obj_module_t record_flash_user_cmodule = {
    .base = { &mp_type_module },
    .globals = (mp_obj_dict_t *)&record_flash_globals,
};

MP_REGISTER_MODULE(MP_QSTR_record_flash, record_flash_user_cmodule);
