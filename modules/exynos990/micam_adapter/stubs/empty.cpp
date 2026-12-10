// HyOS990: an empty shared library. rodin's RAW plugins (the ArcSoft super night, RAW HDR and RAW SR
// wrappers) list the MediaTek libmtkcam_metadata.so and libgralloc_extra.so as DT_NEEDED but import
// no symbol from either (checked against their dynamic symbol tables, 08/12/2026). These stubs
// carry only those SONAMEs, so the plugins load without the MediaTek camera stack (libmtkcam_*,
// libged, libladder...). By At30c, GPL-3.0-or-later.
