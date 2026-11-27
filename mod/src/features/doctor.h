#pragma once
/* The Ranger HQ doctor's two calls (InXileScripts.<HealPcsWithDoctorImpl>d__299.MoveNext, 0x18115AFC0). Main thread,
 * host only: Mob.CallRpcSetState logs "called on client" and does nothing on a guest. Every call is exception-checked
 * (wl3_ui_invoke_checked), so a throw is logged and answers 0 or NULL instead of unwinding into the game frame the
 * caller runs in. */
int wl3_doctor_bind(void);        /* each user's post-init: 1 when every method is at its RVA */
int wl3_doctor_raise(void *pc);   /* Mob.SetState(Alive, false) then Mob.CallRpcSetState(Alive); 1 when neither threw */
void *wl3_doctor_heal(void *pcs); /* InXileScripts.HealWithDoctorPcList(List<Pc>): its Coroutine, NULL when none started */
