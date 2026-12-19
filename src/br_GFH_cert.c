/*****************************************************************************
 *
 * Filename:
 * ---------
 *   br_GFH_cert.c
 *
 * Project:
 * --------
 *   MT6260A BootROM
 *
 * Description:
 * ------------
 *   GFH: certificate image check.
 *
 *============================================================================
 ****************************************************************************/
#include "br_sw_types.h"
#include "br_clib.h"
#include "br_boot.h"
#include "br_bootimg.h"
#include "br_range.h"
#include "br_GFH.h"

/*****************************************************************************
 * Code
 *****************************************************************************/

/**********************************************************
Description : Check the "SCTL" "CERT" signature of a section.
Input       : img, cert
Output      : BROM_IMG_OK, BROM_IMG_ERR_HEADER, BROM_IMG_ERR_CERT_NULL (no
              section), BROM_IMG_ERR_CERT_SIG (bad signature)
***********************************************************/
U32 brom_imgCheckCert(const U8 *img, const U8 *cert)
{
   U32 r = BROM_IMG_OK;

   if (0 == img)
   {
      return BROM_IMG_ERR_HEADER;
   }

   if (0 == cert)
   {
      return BROM_IMG_ERR_CERT_NULL;
   }

   if ((0x4C544353 != BROM_GFH_TAG(cert)->m_tag0) || (0x54524543 != BROM_GFH_TAG(cert)->m_tag1))
   {
      return BROM_IMG_ERR_CERT_SIG;
   }

   return r;
}
