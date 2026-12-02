/*
 * errtext.c — hata kodu -> okunur ileti
 */
#include "errtext.h"
#include "kernel_layout.h"

const char *err_text(int err)
{
    switch (-err) {
    case E_NOENT:       return "boyle bir dosya ya da klasor yok";
    case E_NOTDIR:      return "klasor degil";
    case E_ISDIR:       return "bu bir klasor";
    case E_ROFS:        return "salt okunur dosya sistemi";
    case E_INVAL:       return "gecersiz arguman";
    case E_MFILE:       return "cok fazla acik dosya";
    case E_NAMETOOLONG: return "ad cok uzun";
    case E_NOMEM:       return "bellek kalmadi";
    case E_ACCES:       return "bu dosyada yapilamaz";
    case E_EXIST:       return "zaten var";
    case E_NOTEMPTY:    return "klasor bos degil";
    case E_NOSPC:       return "diskte yer kalmadi";
    case E_FBIG:        return "dosya cok buyuk (en fazla 6144 bayt)";
    case E_BUSY:        return "kullanimda";
    case E_XDEV:        return "baska bir dosya sistemine tasinamaz";
    case E_IO:          return "flash'a yazilamadi";
    case E_NOSYS:       return "bu surumde yok";
    default:            return "hata";
    }
}
