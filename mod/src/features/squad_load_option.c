/* t51: compatibility interface for t43's harness. The Gameplay injection moved
 * to mod_options_ui; squad_load.c and ShowSquadScreenOnLoad retain their behavior.
 * Keep the feature name/3P flag to avoid an unrelated fingerprint inventory removal. */
#include "../core/framework.h"
#include "mod_options_api.h"
void *wl3_squad_load_option_element(void) {return wl3_mo_element(WL3_MO_SQUAD);}
static const char *const deps[]={"squad_load","mod_options_ui"};
static wl3_feature squad_load_option={"squad_load_option",WL3_REQUIRES_3P,NULL,0,NULL,0,NULL,0,NULL,deps,WL3_COUNT(deps),0,0};
WL3_REGISTER(squad_load_option);
