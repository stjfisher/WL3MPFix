#include "../core/framework.h"
// AIAction_Attack.Init (RVA 0xEAFEA0), from `mov r14d, [rbx+0E4h]` to the store of the Min result.
static const unsigned char attack_init_original[] = {
    0x44, 0x8B, 0xB3, 0xE4, 0x00, 0x00, 0x00,       // mov   r14d, [rbx+0E4h]   RoundsPerAttack
    0x8B, 0xB6, 0xB8, 0x00, 0x00, 0x00,             // mov   esi, [rsi+0B8h]    ammoLoaded
    0xF6, 0x81, 0x2F, 0x01, 0x00, 0x00, 0x02,       // test  byte [rcx+12Fh], 2 (Mathf cctor check)
    0x74, 0x0E,                                     // je
    0x44, 0x39, 0xA1, 0xE0, 0x00, 0x00, 0x00,       // cmp   [rcx+0E0h], r12d
    0x75, 0x05,                                     // jne
    0xE8, 0x00, 0x00, 0x00, 0x00,                   // call  il2cpp_runtime_class_init
    0x45, 0x33, 0xC0,                               // xor   r8d, r8d
    0x8B, 0xD6,                                     // mov   edx, esi
    0x41, 0x8B, 0xCE,                               // mov   ecx, r14d
    0xE8, 0x00, 0x00, 0x00, 0x00,                   // call  UnityEngine.Mathf.Min(int, int)
    0x89, 0x83, 0xE4, 0x00, 0x00, 0x00,             // mov   [rbx+0E4h], eax    numberofAttacksRemaining
};
static const unsigned char attack_init_mask[] = {
    1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1,
    1, 1,
    1, 1, 1, 1, 1, 1, 1,
    1, 1,
    1, 0, 0, 0, 0,
    1, 1, 1,
    1, 1,
    1, 1, 1,
    1, 0, 0, 0, 0,
    1, 1, 1, 1, 1, 1,
};
static const unsigned char attack_init_replacement[] = {
    0x44, 0x39, 0xF6,                               // cmp   esi, r14d
    0x41, 0x0F, 0x4F, 0xF6,                         // cmovg esi, r14d
    0x83, 0xFE, 0x01,                               // cmp   esi, 1
    0x83, 0xD6, 0x00,                               // adc   esi, 0
    0x89, 0xB3, 0xE4, 0x00, 0x00, 0x00,             // mov   [rbx+0E4h], esi
};

/* Rel32 call operands in the signature explain the only mask wildcards. */
static const wl3_fixup ammo_fixups[]={{32,36,WL3_REL32},{45,49,WL3_REL32}};
const wl3_patch wl3_ammo_patch = {
    {"AIAction_Attack.Init: never plan zero shots",0xEB0131,attack_init_original,attack_init_mask,
     sizeof(attack_init_original),ammo_fixups,WL3_COUNT(ammo_fixups)},
    0x24,sizeof(attack_init_replacement),WL3_BYTES,attack_init_replacement,0,NULL
};
static wl3_feature ammo_fix={"ammo_fix",0,&wl3_ammo_patch,1,NULL,0,NULL,0,NULL,NULL,0,0,0};
WL3_REGISTER(ammo_fix);
