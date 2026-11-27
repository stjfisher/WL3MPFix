#pragma once
#include "../core/il2cpp.h"
/* Scalar access only after a corresponding wl3_offset_check passes. Offsets include object header.
   Managed-reference writes MUST use wl3_store_reference instead. */
#define WL3_FIELD(type, object, offset) (*(type *)((unsigned char *)(object)+(offset)))
/* dump/il2cpp.h WastelandNetworkManager_Fields, Mob_Fields; dump.cs field offsets. */
#define WL3_NET_LOCAL_FACTION 0x110
#define WL3_MOB_FACTION 0x164
