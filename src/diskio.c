#include "ff.h"
#include "diskio.h"
#include "sd_driver.h"
static DSTATUS sd_status = STA_NOINIT;
DSTATUS disk_initialize(BYTE pdrv){
    if(pdrv != 0){
        return STA_NOINIT;
    }
    if(sd_status & STA_NOINIT){
        if(sd_init()){
            sd_status = 0;
        }
    }
    return sd_status;
}
DSTATUS disk_status(BYTE pdrv){
    if(pdrv != 0){
        return STA_NOINIT;
    }
    return sd_status;
}
DRESULT disk_read(BYTE pdrv, BYTE *buffer, LBA_t sector, UINT count){
    if(pdrv != 0 || buffer == NULL || count == 0){
        return RES_PARERR;
    }
    if(sd_status & STA_NOINIT){
        return RES_NOTRDY;
    }
    for(UINT i = 0; i < count; i++){
        if(!sd_read_sector(sector + i, buffer + i * SD_SECTOR_SIZE)){
            return RES_ERROR;
        }
    }
    return RES_OK;
}
#if FF_FS_READONLY == 0
DRESULT disk_write(BYTE pdrv, const BYTE *buffer, LBA_t sector, UINT count){
    if(pdrv != 0 || buffer == NULL || count == 0){
        return RES_PARERR;
    }
    if(sd_status & STA_NOINIT){
        return RES_NOTRDY;
    }
    for(UINT i = 0; i < count; i++){
        if(!sd_write_sector(sector + i, buffer + i * SD_SECTOR_SIZE)){
            return RES_ERROR;
        }
    }
    return RES_OK;
}
#endif
DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buffer){
    if(pdrv != 0){
        return RES_PARERR;
    }
    if(sd_status & STA_NOINIT){
        return RES_NOTRDY;
    }
    switch(cmd){
        case CTRL_SYNC:
            return RES_OK;
        case GET_SECTOR_SIZE:
            if(buffer == NULL){
                return RES_PARERR;
            }
            *(WORD *)buffer = SD_SECTOR_SIZE;
            return RES_OK;
        default:
            return RES_PARERR;
    }
}
#if FF_FS_NORTC == 0
DWORD get_fattime(void){
    return ((DWORD)(2026 - 1980) << 25) | ((DWORD)12 << 21) | ((DWORD)3 << 16);
}
#endif